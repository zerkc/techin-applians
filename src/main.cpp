#include <gst/gst.h>
#include <glib.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <memory>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include "env_config.hpp"
#include "azure_settings.hpp"
#include "azure_iot_manager.hpp"
#include "probes.hpp"
#include "fps_meter.hpp"
#include "buzzer.hpp"
#include "debug_flag.hpp"

static GMainLoop *loop = NULL;

// Used when APP_ROOT is not set. Matches the path the Jetson deployment has always used.
static const char *DEFAULT_APP_ROOT = "/workspace/techint_epp";
// Placeholder written in the versioned config files; replaced with APP_ROOT at startup.
static const char *APP_ROOT_TOKEN = "@APP_ROOT@";

static void cb_rtspsrc_newpad (GstElement * rtspsrc, GstPad * pad, gpointer data) {
    GstElement *depay = (GstElement *) data;
    GstPad *sink_pad = gst_element_get_static_pad (depay, "sink");
    if (sink_pad && !gst_pad_is_linked (sink_pad)) {
        GstCaps *caps = gst_pad_query_caps (pad, NULL);
        GstStructure *str = gst_caps_get_structure (caps, 0);
        if (g_strrstr (gst_structure_get_name (str), "rtp")) gst_pad_link (pad, sink_pad);
        if (caps) gst_caps_unref (caps);
    }
    if (sink_pad) gst_object_unref (sink_pad);
}

static std::string read_text_file (const std::string &path) {
    std::ifstream in(path.c_str());
    if (!in) throw std::runtime_error("cannot read config file " + path);
    std::ostringstream buf;
    buf << in.rdbuf();
    return buf.str();
}

static void write_text_file (const std::string &path, const std::string &content) {
    std::ofstream out(path.c_str(), std::ios::binary | std::ios::trunc);
    if (!out) throw std::runtime_error("cannot write generated config " + path);
    out << content;
}

// Reads a versioned config and substitutes @APP_ROOT@ with the configured root.
static std::string resolve_config (const std::string &path, const std::string &app_root) {
    return envcfg::replace_all(read_text_file(path), APP_ROOT_TOKEN, app_root);
}

static std::string strip_trailing_slashes (std::string path) {
    while (path.size() > 1 && path[path.size() - 1] == '/') path.erase(path.size() - 1);
    return path;
}

// MODEL_VERSION / ANALYTICS_VERSION are folder names under models/ and analytics/.
static void require_folder_name (const std::string &key, const std::string &value) {
    if (value.empty() || value[0] == '.' || value.find('/') != std::string::npos) {
        throw std::runtime_error(key + " must be a plain folder name such as v1 or v2, got '" + value + "'");
    }
}

// Generated config copies live in /tmp/techint_cfg_<pid>/ and are removed when the app exits.
class GeneratedConfigs {
public:
    GeneratedConfigs() : dir_("/tmp/techint_cfg_" + std::to_string((long) getpid())) {
        mkdir(dir_.c_str(), 0700);  // EEXIST is fine; write_text_file reports real failures
    }
    ~GeneratedConfigs() {
        for (size_t i = 0; i < files_.size(); ++i) std::remove(files_[i].c_str());
        rmdir(dir_.c_str());
    }
    std::string write (const std::string &name, const std::string &content) {
        std::string path = dir_ + "/" + name;
        write_text_file(path, content);
        files_.push_back(path);
        return path;
    }
private:
    std::string dir_;
    std::vector<std::string> files_;
};

// ---- Bench mode (BENCH=1, see make bench) ----
// The hooks below are connected only when bench is on, so a normal run has no extra probes.
static fpsmeter::FpsMeter *g_bench_meter = NULL;
static std::chrono::steady_clock::time_point g_bench_last_report;

// Input count: one buffer per decoder src pad, before the streammux. user_data is the 0-based camera index.
static GstPadProbeReturn bench_decoder_probe (GstPad *pad, GstPadProbeInfo *info, gpointer user_data) {
    (void) pad; (void) info;
    g_bench_meter->tick_in(GPOINTER_TO_INT(user_data));
    return GST_PAD_PROBE_OK;
}

// Output count: one count per frame on the analytics src pad, before the tiler (source_id is only reliable here).
static GstPadProbeReturn bench_analytics_probe (GstPad *pad, GstPadProbeInfo *info, gpointer user_data) {
    (void) pad; (void) user_data;
    GstBuffer *buf = GST_PAD_PROBE_INFO_BUFFER (info);
    NvDsBatchMeta *batch_meta = buf ? gst_buffer_get_nvds_batch_meta (buf) : NULL;
    if (batch_meta) {
        for (NvDsFrameMetaList *l_frame = batch_meta->frame_meta_list; l_frame != NULL; l_frame = l_frame->next) {
            NvDsFrameMeta *frame_meta = (NvDsFrameMeta *) l_frame->data;
            if (frame_meta) g_bench_meter->tick_out(static_cast<int>(frame_meta->source_id));
        }
    }
    return GST_PAD_PROBE_OK;
}

// Same as analytics_src_pad_buffer_probe, plus the time it took. Connected instead of it only in bench mode.
static GstPadProbeReturn bench_timed_final_probe (GstPad *pad, GstPadProbeInfo *info, gpointer user_data) {
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
    GstPadProbeReturn rc = analytics_src_pad_buffer_probe (pad, info, user_data);
    std::chrono::steady_clock::time_point t1 = std::chrono::steady_clock::now();
    g_bench_meter->add_probe_ns (std::chrono::duration_cast<std::chrono::nanoseconds> (t1 - t0).count());
    return rc;
}

// Runs on the main loop once per second. Uses the real time since the previous report, not the nominal 1 s.
static gboolean bench_report_tick (gpointer user_data) {
    (void) user_data;
    std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
    double elapsed = std::chrono::duration<double> (now - g_bench_last_report).count();
    g_bench_last_report = now;
    std::cout << g_bench_meter->report(elapsed) << std::endl;
    return TRUE;
}

static int run_app () {
    // ---- Settings: real environment > .env > defaults (see src/env_config.hpp) ----
    std::string env_file = envcfg::env_file_path();
    envcfg::Config cfg = envcfg::Config::from_file(env_file);

    std::string app_root = strip_trailing_slashes(cfg.get_string("APP_ROOT", DEFAULT_APP_ROOT));
    std::string model_version = cfg.get_string("MODEL_VERSION", "v2");
    std::string analytics_version = cfg.get_string("ANALYTICS_VERSION", "v2");
    require_folder_name("MODEL_VERSION", model_version);
    require_folder_name("ANALYTICS_VERSION", analytics_version);

    int camera_count = cfg.get_int("CAMERA_COUNT", 2);
    if (camera_count < 1) throw std::runtime_error("CAMERA_COUNT must be at least 1, got " + std::to_string(camera_count));

    // URLs are never printed: they carry RTSP credentials.
    std::vector<std::string> camera_urls;
    for (int i = 1; i <= camera_count; ++i) {
        camera_urls.push_back(cfg.require_string("CAMERA_" + std::to_string(i) + "_URL"));
    }

    std::cout << "[CONFIG] APP_ROOT=" << app_root << " MODEL_VERSION=" << model_version
              << " ANALYTICS_VERSION=" << analytics_version << " CAMERA_COUNT=" << camera_count << std::endl;
    if (!cfg.file_loaded()) std::cout << "[CONFIG] no .env file at " << env_file << "; using environment only" << std::endl;

    // ALIGN_MODE=1 (make test-align, default off): one tile + Azure crop per column camera from the first valid mosaic
    // frame, then the full mosaic, then the app exits by itself. Azure and the buzzer are forced off. The column probe
    // is required, so BENCH_NOBGR (which removes it) is rejected. ALIGN_DIR is relative to APP_ROOT unless absolute.
    bool align_on = cfg.get_bool("ALIGN_MODE", false);
    std::string align_dir;
    if (align_on) {
        if (cfg.get_string("BENCH_NOBGR", "") == "1") {
            throw std::runtime_error("ALIGN_MODE=1 cannot be combined with BENCH_NOBGR=1: align needs the column probe, which BENCH_NOBGR removes");
        }
        std::string dir = cfg.get_string("ALIGN_DIR", "align");
        if (dir.empty()) dir = "align";
        if (dir[0] != '/') dir = app_root + "/" + dir;
        struct stat st;
        bool is_dir = stat(dir.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
        if (!is_dir && mkdir(dir.c_str(), 0755) != 0) throw std::runtime_error("cannot create ALIGN_DIR " + dir);
        align_dir = dir;
        std::cout << "[CONFIG] ALIGN_MODE=1 ALIGN_DIR=" << align_dir << ": Azure off, buzzer off, one capture per column camera then exit" << std::endl;
    }

    // ALERT_COOLDOWN_SECONDS: the same camera + tracker + event code is blocked for this window in every alert path.
    // 0 disables it. A negative or non-integer value throws here, before the pipeline is built (main prints [FATAL]).
    int alert_cooldown = envcfg::alert_cooldown_seconds(cfg, kAlertCooldownDefaultSeconds);
    set_alert_cooldown_seconds(alert_cooldown);
    std::cout << "[CONFIG] ALERT_COOLDOWN_SECONDS=" << alert_cooldown << std::endl;

    // DEBUG=1 (default off) logs the [REGLA COMPILADA] line of debug-only events (cloud codes 20 and 21). Nothing else changes.
    // A non-boolean value throws here (main prints [FATAL]).
    bool debug_on = cfg.get_bool("DEBUG", false);
    set_debug_enabled(debug_on);
    std::cout << "[CONFIG] DEBUG=" << (debug_on ? 1 : 0) << std::endl;

    // BUZZER_ENABLED=1 (default off) starts the Arduino Nano buzzer on BUZZER_DEVICE (default /dev/ttyUSB0).
    // Off means no serial port is opened and no thread is started. A non-boolean value throws here (main prints [FATAL]).
    bool buzzer_on = !align_on && cfg.get_bool("BUZZER_ENABLED", false);
    std::string buzzer_device = cfg.get_string("BUZZER_DEVICE", "/dev/ttyUSB0");
    if (buzzer_on) {
        std::cout << "[CONFIG] BUZZER_ENABLED=1 BUZZER_DEVICE=" << buzzer_device << std::endl;
        buzzer_notifier().start(buzzer_device);
    } else {
        std::cout << "[CONFIG] BUZZER_ENABLED=0: buzzer off" << std::endl;
    }

    // BENCH=1 (real env > .env): Azure is never configured, so telemetry stays off, and FPS is printed every second.
    // BENCH_NOBGR=1 is an experiment that implies bench mode: tiler, OSD and BGR conversion are removed from the pipeline.
    bool nobgr = cfg.get_string("BENCH_NOBGR", "") == "1";
    bool bench = nobgr || cfg.get_string("BENCH", "") == "1";
    if (nobgr) {
        std::cout << "[BENCH] NOBGR experiment: no tiler/OSD/BGR, detection rules and column check are OFF (measures raw pipeline throughput)" << std::endl;
    } else if (bench) {
        std::cout << "[BENCH] mode on: Azure disabled, live per-camera FPS every second" << std::endl;
    } else if (align_on) {
        // ALIGN: Azure is never configured (no settings read, nothing sent); the captures are local files.
    } else {
        // Azure IoT Hub is optional: missing or empty settings disable telemetry and never stop the app.
        // The key is never printed.
        AzureSettings azure = AzureSettings::from_config(cfg);
        AzureIoTManager::configure(azure);
        if (!azure.enabled()) {
            std::cout << "[CONFIG] Azure disabled: set AZURE_IOTHUB_HOSTNAME, AZURE_DEVICE_ID and AZURE_DEVICE_KEY" << std::endl;
        }
    }

    // ---- Generated config copies with APP_ROOT substituted ----
    std::string models_dir = app_root + "/models/" + model_version;
    std::string analytics_src = app_root + "/analytics/" + analytics_version + "/config_nvdsanalytics.txt";

    std::string analytics_original = resolve_config(analytics_src, app_root);
    std::set<int> roi_streams = envcfg::roi_stream_ids(analytics_original);
    std::cout << "[CONFIG] analytics " << analytics_version << ": " << roi_streams.size() << " ROI group(s) for "
              << camera_count << " camera(s)" << std::endl;
    for (int i = 0; i < camera_count; ++i) {
        if (!roi_streams.count(i)) {
            std::cout << "[CONFIG] CAMERA_" << (i + 1) << " has no ROI group: PPE detection only" << std::endl;
        }
    }
    // Column polygons for the column check (cameras 0 and 1) come from the same config text. Logs each channel.
    set_column_rois(envcfg::roi_columna_polygons(analytics_original), camera_count);

    // ALIGN: the column channels to capture. With none there is nothing to do, so exit before building the pipeline.
    if (align_on) {
        align_setup(align_dir, loop, camera_count);
        if (g_align_progress.expected_count() == 0) {
            std::cout << "[ALIGN] no column channel with a valid polygon: nothing to capture, exiting" << std::endl;
            return 0;
        }
    }

    GeneratedConfigs generated;
    std::string person_cfg  = generated.write("config_infer_person.txt",  resolve_config(models_dir + "/config_infer_person.txt", app_root));
    std::string cascos_cfg  = generated.write("config_infer_cascos.txt",  resolve_config(models_dir + "/config_infer_cascos.txt", app_root));
    std::string mangas_cfg  = generated.write("config_infer_mangas.txt",  resolve_config(models_dir + "/config_infer_mangas.txt", app_root));
    std::string analytics_cfg = generated.write("config_nvdsanalytics.txt",
                                                envcfg::with_default_roi_groups(analytics_original, camera_count));

    // ---- Pipeline ----
    g_camera_count = camera_count;

    GstElement *pipeline   = gst_pipeline_new ("pipeline-techint-cpp-j01");
    GstElement *streammux  = gst_element_factory_make ("nvstreammux", "streammux");
    GstElement *pgie       = gst_element_factory_make ("nvinfer", "primary-gie");
    GstElement *tracker    = gst_element_factory_make ("nvtracker", "tracker_techint");
    GstElement *sgie1      = gst_element_factory_make ("nvinfer", "secondary-gie-cascos");
    GstElement *sgie2      = gst_element_factory_make ("nvinfer", "secondary-gie-mangas");
    GstElement *analytics  = gst_element_factory_make ("nvdsanalytics", "analytics");
    GstElement *tiler      = gst_element_factory_make ("nvmultistreamtiler", "tiler");
    GstElement *osd        = gst_element_factory_make ("nvdsosd", "osd");
    GstElement *nvvidconv  = gst_element_factory_make ("nvvideoconvert", "nvvidconv");
    GstElement *capsfilter = gst_element_factory_make ("capsfilter", "capsfilter");
    GstElement *sink       = gst_element_factory_make ("fakesink", "sink");

    if (!pipeline || !streammux || !pgie || !tracker || !sgie1 || !sgie2 || !analytics || !tiler || !osd || !nvvidconv || !capsfilter || !sink) {
        std::cout << "Error creando componentes GStreamer" << std::endl; return -1;
    }

    // One rtspsrc -> rtph265depay -> h265parse -> nvv4l2decoder chain per camera (element names are 1-based: src1, dec1, ...).
    std::vector<GstElement *> srcs, depays, parses, decs;
    for (int i = 1; i <= camera_count; ++i) {
        std::string n = std::to_string(i);
        GstElement *src   = gst_element_factory_make ("rtspsrc", ("src" + n).c_str());
        GstElement *depay = gst_element_factory_make ("rtph265depay", ("depay" + n).c_str());
        GstElement *parse = gst_element_factory_make ("h265parse", ("parse" + n).c_str());
        GstElement *dec   = gst_element_factory_make ("nvv4l2decoder", ("dec" + n).c_str());
        if (!src || !depay || !parse || !dec) {
            std::cout << "Error creando componentes GStreamer (camera " << i << ")" << std::endl; return -1;
        }
        srcs.push_back(src); depays.push_back(depay); parses.push_back(parse); decs.push_back(dec);
    }

    int tiler_rows = 1, tiler_cols = 1;
    envcfg::tiler_grid(camera_count, tiler_rows, tiler_cols);

    for (int i = 0; i < camera_count; ++i) {
        g_object_set (G_OBJECT (srcs[i]), "location", camera_urls[i].c_str(), "latency", 200, "protocols", 4, "drop-on-latency", TRUE, NULL);
    }

    g_object_set (G_OBJECT (streammux), "width", 1920, "height", 1080, "batch-size", camera_count, "batched-push-timeout", 40000, "live-source", TRUE, "nvbuf-memory-type", 0, NULL);
    g_object_set (G_OBJECT (tiler), "rows", tiler_rows, "columns", tiler_cols, "width", 1920, "height", 1080, NULL);

    g_object_set (G_OBJECT (pgie), "config-file-path", person_cfg.c_str(), "interval", 0, NULL);
    g_object_set (G_OBJECT (sgie1), "config-file-path", cascos_cfg.c_str(), NULL);
    g_object_set (G_OBJECT (sgie2), "config-file-path", mangas_cfg.c_str(), NULL);

    // nvdsanalytics takes its settings through the "config-file" property.
    g_object_set (G_OBJECT (analytics), "config-file", analytics_cfg.c_str(), NULL);

    g_object_set (G_OBJECT (tracker),
        "ll-lib-file", "/opt/nvidia/deepstream/deepstream/lib/libnvds_nvmultiobjecttracker.so",
        "ll-config-file", "/opt/nvidia/deepstream/deepstream/samples/configs/deepstream-app/config_tracker_NvDCF_perf.yml",
        "tracker-width", 640, "tracker-height", 384, NULL);

    g_object_set (G_OBJECT (nvvidconv), "nvbuf-memory-type", 0, "compute-hw", 1, NULL);
    g_object_set (G_OBJECT (sink), "sync", FALSE, NULL);

    GstCaps *caps = gst_caps_from_string("video/x-raw, format=(string)BGR");
    g_object_set (G_OBJECT (capsfilter), "caps", caps, NULL); gst_caps_unref (caps);

    if (nobgr) {
        // NOBGR: tiler, OSD, BGR converter and capsfilter are not part of the pipeline, so release them here.
        gst_object_unref (tiler); gst_object_unref (osd); gst_object_unref (nvvidconv); gst_object_unref (capsfilter);
        gst_bin_add_many (GST_BIN (pipeline), streammux, pgie, tracker, sgie1, sgie2, analytics, sink, NULL);
    } else {
        gst_bin_add_many (GST_BIN (pipeline), streammux, pgie, tracker, sgie1, sgie2, analytics, tiler, osd, nvvidconv, capsfilter, sink, NULL);
    }
    for (int i = 0; i < camera_count; ++i) {
        gst_bin_add_many (GST_BIN (pipeline), srcs[i], depays[i], parses[i], decs[i], NULL);
        g_signal_connect (G_OBJECT (srcs[i]), "pad-added", G_CALLBACK (cb_rtspsrc_newpad), depays[i]);
        gst_element_link_many (depays[i], parses[i], decs[i], NULL);
    }

    // Each decoder feeds its own streammux request pad: sink_0 .. sink_{N-1}.
    for (int i = 0; i < camera_count; ++i) {
        std::string pad_name = "sink_" + std::to_string(i);
        GstPad *mux_sink_pad = gst_element_request_pad_simple (streammux, pad_name.c_str());
        GstPad *dec_src_pad  = gst_element_get_static_pad (decs[i], "src");
        gst_pad_link (dec_src_pad, mux_sink_pad);
        if (mux_sink_pad) gst_object_unref (mux_sink_pad);
        if (dec_src_pad) gst_object_unref (dec_src_pad);
    }

    // Bench probes (BENCH=1 only): input per decoder pad, output per frame before the tiler.
    std::unique_ptr<fpsmeter::FpsMeter> bench_meter;
    if (bench) {
        bench_meter.reset(new fpsmeter::FpsMeter(camera_count));
        g_bench_meter = bench_meter.get();
        for (int i = 0; i < camera_count; ++i) {
            GstPad *dec_src_pad = gst_element_get_static_pad (decs[i], "src");
            gst_pad_add_probe (dec_src_pad, GST_PAD_PROBE_TYPE_BUFFER, bench_decoder_probe, GINT_TO_POINTER (i), NULL);
            if (dec_src_pad) gst_object_unref (dec_src_pad);
        }
        GstPad *analytics_src_pad = gst_element_get_static_pad (analytics, "src");
        gst_pad_add_probe (analytics_src_pad, GST_PAD_PROBE_TYPE_BUFFER, bench_analytics_probe, NULL, NULL);
        if (analytics_src_pad) gst_object_unref (analytics_src_pad);
    }

    if (nobgr) {
        gst_element_link_many (streammux, pgie, tracker, sgie1, sgie2, analytics, sink, NULL);
        // No final probe in NOBGR mode: it reads BGR frames from the capsfilter, which is not in the pipeline. probe_ms stays 0.0.
    } else {
        gst_element_link_many (streammux, pgie, tracker, sgie1, sgie2, analytics, tiler, osd, nvvidconv, capsfilter, sink, NULL);

        // Probe at the end of the chain: it sees the tiled frame with the analytics overlays already drawn.
        GstPadProbeCallback final_probe = analytics_src_pad_buffer_probe;
        if (bench) final_probe = bench_timed_final_probe;
        GstPad *conv_src_pad_final = gst_element_get_static_pad (capsfilter, "src");
        gst_pad_add_probe (conv_src_pad_final, GST_PAD_PROBE_TYPE_BUFFER, final_probe, NULL, NULL);
        if (conv_src_pad_final) gst_object_unref (conv_src_pad_final);
    }

    if (bench) {
        g_bench_last_report = std::chrono::steady_clock::now();
        g_timeout_add_seconds (1, bench_report_tick, NULL);
    }
    std::cout << ">>> [PIPELINE CONSAGRADO] Módulo nvdsanalytics encendido de par en par. Inicializando..." << std::endl;
    gst_element_set_state (pipeline, GST_STATE_PLAYING);
    g_main_loop_run (loop);

    gst_element_set_state (pipeline, GST_STATE_NULL);
    gst_object_unref (GST_OBJECT (pipeline));
    return 0;  // GeneratedConfigs removes the temporary config copies here
}

int main (int argc, char *argv[]) {
    gst_init (&argc, &argv);
    loop = g_main_loop_new (NULL, FALSE);
    int rc = -1;
    try {
        rc = run_app();
    } catch (const std::exception &e) {
        std::cerr << "[FATAL] " << e.what() << std::endl;
    }
    g_main_loop_unref (loop);
    return rc;
}
