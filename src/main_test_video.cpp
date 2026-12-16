#include <gst/gst.h>
#include <glib.h>
#include <iostream>
#include "probes.hpp"
#include "env_config.hpp"
#include "azure_settings.hpp"
#include "azure_iot_manager.hpp"

static GMainLoop *loop = NULL;

static void cb_eos_test (GstBus *bus, GstMessage *msg, gpointer data) {
    std::cout << "🏁 [MODO TEST] Fin del video alcanzado. Cerrando pipeline de pruebas..." << std::endl;
    g_main_loop_quit (loop);
}

int main (int argc, char *argv[]) {
    if (argc < 2) {
        std::cout << "⚠️ [ERROR TEST] Falta pasar el path del video." << std::endl;
        return -1;
    }
    std::string video_path = argv[1];

    // Same Azure settings as the main application: real environment > .env. Missing settings disable telemetry.
    AzureSettings azure = AzureSettings::from_config(envcfg::Config::from_file(envcfg::env_file_path()));
    AzureIoTManager::configure(azure);
    if (!azure.enabled()) {
        std::cout << "[CONFIG] Azure disabled: set AZURE_IOTHUB_HOSTNAME, AZURE_DEVICE_ID and AZURE_DEVICE_KEY" << std::endl;
    }

    gst_init (&argc, &argv);
    loop = g_main_loop_new (NULL, FALSE);

    GstElement *pipeline   = gst_pipeline_new ("pipeline-techint-test-video");
    GstElement *src        = gst_element_factory_make ("filesrc", "file-source");
    GstElement *demux      = gst_element_factory_make ("qtdemux", "qtdemux");
    GstElement *parse      = gst_element_factory_make ("h264parse", "h264parse");
    GstElement *dec        = gst_element_factory_make ("nvv4l2decoder", "nvv4l2decoder");
    GstElement *streammux  = gst_element_factory_make ("nvstreammux", "streammux");
    GstElement *pgie       = gst_element_factory_make ("nvinfer", "primary-gie");
    GstElement *tracker    = gst_element_factory_make ("nvtracker", "tracker_techint");
    GstElement *sgie1      = gst_element_factory_make ("nvinfer", "secondary-gie-cascos");
    GstElement *sgie2      = gst_element_factory_make ("nvinfer", "secondary-gie-mangas");
    GstElement *tiler      = gst_element_factory_make ("nvmultistreamtiler", "tiler");
    GstElement *osd        = gst_element_factory_make ("nvdsosd", "osd");
    GstElement *nvvidconv  = gst_element_factory_make ("nvvideoconvert", "nvvidconv");
    GstElement *capsfilter = gst_element_factory_make ("capsfilter", "capsfilter");
    GstElement *sink       = gst_element_factory_make ("fakesink", "sink");

    if (!pipeline || !src || !demux || !parse || !dec || !streammux || !pgie || !tracker || 
        !sgie1 || !sgie2 || !tiler || !osd || !nvvidconv || !capsfilter || !sink) {
        std::cout << "Error creando componentes GStreamer para Test" << std::endl; return -1;
    }

    g_object_set (G_OBJECT (src), "location", video_path.c_str(), NULL);
    g_object_set (G_OBJECT (streammux), "width", 1920, "height", 1080, "batch-size", 1, "batched-push-timeout", 40000, "nvbuf-memory-type", 0, NULL);
    g_object_set (G_OBJECT (tiler), "rows", 1, "columns", 1, "width", 1920, "height", 1080, NULL);
    
    g_object_set (G_OBJECT (pgie), "config-file-path", "/workspace/techint_epp/configs/config_infer_person.txt", NULL);
    g_object_set (G_OBJECT (sgie1), "config-file-path", "/workspace/techint_epp/configs/config_infer_cascos.txt", NULL);
    g_object_set (G_OBJECT (sgie2), "config-file-path", "/workspace/techint_epp/configs/config_infer_mangas.txt", NULL);

    g_object_set (G_OBJECT (tracker),
        "ll-lib-file", "/opt/nvidia/deepstream/deepstream/lib/libnvds_nvmultiobjecttracker.so",
        "ll-config-file", "/opt/nvidia/deepstream/deepstream/samples/configs/deepstream-app/config_tracker_NvDCF_perf.yml",
        "tracker-width", 640, "tracker-height", 384, NULL);

    g_object_set (G_OBJECT (nvvidconv), "nvbuf-memory-type", 0, "compute-hw", 1, NULL);
    g_object_set (G_OBJECT (sink), "sync", FALSE, NULL); 

    GstCaps *caps = gst_caps_from_string("video/x-raw, format=(string)BGR");
    g_object_set (G_OBJECT (capsfilter), "caps", caps, NULL); gst_caps_unref (caps);

    gst_bin_add_many (GST_BIN (pipeline), src, demux, parse, dec, streammux, pgie, tracker, sgie1, sgie2, tiler, osd, nvvidconv, capsfilter, sink, NULL);
    gst_element_link_many (parse, dec, NULL);

    g_signal_connect (demux, "pad-added", G_CALLBACK (+[](GstElement *src_el, GstPad *pad, gpointer data) {
        GstElement *parse_el = (GstElement *)data; GstPad *sink_pad = gst_element_get_static_pad (parse_el, "sink");
        if (gst_pad_is_linked (sink_pad)) { gst_object_unref (sink_pad); return; }
        gst_pad_link (pad, sink_pad); gst_object_unref (sink_pad);
    }), parse);

    gst_element_link_pads (src, "src", demux, "sink");

    GstPad *mux_sink_pad0 = gst_element_request_pad_simple (streammux, "sink_0");
    GstPad *dec_src_pad1  = gst_element_get_static_pad (dec, "src");
    gst_pad_link (dec_src_pad1, mux_sink_pad0);
    if (mux_sink_pad0) gst_object_unref (mux_sink_pad0); if (dec_src_pad1) gst_object_unref (dec_src_pad1);

    gst_element_link_many (streammux, pgie, tracker, sgie1, sgie2, tiler, osd, nvvidconv, capsfilter, sink, NULL);

    GstBus *bus = gst_pipeline_get_bus (GST_PIPELINE (pipeline));
    gst_bus_add_signal_watch (bus);
    g_signal_connect (G_OBJECT (bus), "message::eos", G_CALLBACK (cb_eos_test), NULL);
    gst_object_unref (bus);

    // >>> CAMBIO DE SENSOR PARA TEST: Colgamos el probe de la salida del OSD para el video local <<<
    GstPad *osd_src_pad_final = gst_element_get_static_pad (osd, "src");
    gst_pad_add_probe (osd_src_pad_final, GST_PAD_PROBE_TYPE_BUFFER, analytics_src_pad_buffer_probe, NULL, NULL);
    if (osd_src_pad_final) gst_object_unref (osd_src_pad_final);

    std::cout << "🚀 [MODO TEST AUTOMÁTICO] Procesando cuadro por cuadro: " << video_path << std::endl;
    gst_element_set_state (pipeline, GST_STATE_PLAYING);
    g_main_loop_run (loop);

    gst_element_set_state (pipeline, GST_STATE_NULL);
    gst_object_unref (GST_OBJECT (pipeline)); g_main_loop_unref (loop);
    return 0;
}
