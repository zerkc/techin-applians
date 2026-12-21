#ifndef PROBES_HPP
#define PROBES_HPP

#include <gst/gst.h>
#include <glib.h>
#include <algorithm>
#include <vector>               
#include <fstream>
#include <unistd.h>
#include <cstring>
#include "gstnvdsmeta.h"
#include "analitica_columna.hpp"  
#include "guardar_jpeg.hpp"
#include "env_config.hpp"
#include "align_capture.hpp"
#include "roi_mapping.hpp"

// Algoritmo local integrado de máxima velocidad
static std::string codificar_base64_probes(const unsigned char* data, size_t input_length) {
    static const char encoding_table[] = {'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H',
                                          'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P',
                                          'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X',
                                          'Y', 'Z', 'a', 'b', 'c', 'd', 'e', 'f',
                                          'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n',
                                          'o', 'p', 'q', 'r', 's', 't', 'u', 'v',
                                          'w', 'x', 'y', 'z', '0', '1', '2', '3',
                                          '4', '5', '6', '7', '8', '9', '+', '/'};
    std::string output = ""; output.reserve(((input_length + 2) / 3) * 4);
    for (size_t i = 0; i < input_length; i += 3) {
        uint32_t octet_a = i < input_length ? data[i] : 0;
        uint32_t octet_b = i + 1 < input_length ? data[i + 1] : 0;
        uint32_t octet_c = i + 2 < input_length ? data[i + 2] : 0;
        uint32_t triple = (octet_a << 0x10) + (octet_b << 0x08) + octet_c;
        output.push_back(encoding_table[(triple >> 3 * 6) & 0x3F]);
        output.push_back(encoding_table[(triple >> 2 * 6) & 0x3F]);
        output.push_back(i + 1 < input_length ? encoding_table[(triple >> 1 * 6) & 0x3F] : '=');
        output.push_back(i + 2 < input_length ? encoding_table[(triple >> 0 * 6) & 0x3F] : '=');
    }
    return output;
}

#include <map>
#include <utility>
#include "azure_iot_manager.hpp"
#include "send_cooldown.hpp"
#include "buzzer.hpp"
#include "epp_processor.hpp" 

// Number of cameras in the running pipeline (CAMERA_COUNT). main() sets it before PLAYING.
static int g_camera_count = 2;

// Telemetry id for the camera at source index `index` (0-based). Same mapping as master / hardware_detector.hpp:
// Jetson 01 -> 555, 556; any other host -> 557, 558.
static int telemetry_camera_id (int index, bool es_jetson01) { return (es_jetson01 ? 555 : 557) + index; }

static unsigned long ultimo_envio_columna[2] = {0, 0};
static unsigned long ultimo_print_segundero = 0;

// Column check for one camera. The polygon comes from the active nvdsanalytics config (roi-columna);
// only source indices 0 and 1 have a column check. Other cameras run PPE detection only.
struct CanalColumna {
    int indice;                      // source index (stream id)
    std::vector<PuntoROI> roi;       // ROI polygon in mosaic coordinates
    std::string etiqueta;            // label used in the live monitor line
};

// Column polygons per source index, parsed from the analytics config by main() (see set_column_rois).
static std::map<int, std::vector<std::pair<int, int>>> g_column_rois;

// Installs the polygons from the analytics config. Logs one [CONFIG] line per column channel (0 and 1,
// below camera_count): the polygon in use, or that the column check is skipped.
static void set_column_rois (const std::map<int, std::vector<std::pair<int, int>>>& rois, int camera_count) {
    g_column_rois = rois;
    for (int indice = 0; indice < 2 && indice < camera_count; ++indice) {
        std::map<int, std::vector<std::pair<int, int>>>::const_iterator it = g_column_rois.find(indice);
        if (it == g_column_rois.end()) {
            std::cout << "[CONFIG] CAMERA_" << (indice + 1) << " column check skipped: no valid roi-columna polygon in the analytics config" << std::endl;
            continue;
        }
        std::cout << "[CONFIG] CAMERA_" << (indice + 1) << " column ROI (source " << indice << "):";
        for (size_t k = 0; k < it->second.size(); ++k) {
            std::cout << " " << it->second[k].first << "," << it->second[k].second;
        }
        std::cout << std::endl;
        std::vector<std::pair<int, int>> mosaic = roi_config_to_mosaic(it->second, indice, camera_count, 1920, 1080);
        if (mosaic.empty()) {
            std::cout << "[CONFIG] CAMERA_" << (indice + 1) << " column check skipped: ROI cannot be mapped into the mosaic" << std::endl;
            continue;
        }
        std::cout << "[CONFIG] CAMERA_" << (indice + 1) << " column ROI in mosaic (tile of 1920x1080):";
        for (size_t k = 0; k < mosaic.size(); ++k) {
            std::cout << " " << mosaic[k].first << "," << mosaic[k].second;
        }
        std::cout << std::endl;
    }
}

// One channel per column camera that has a valid polygon. Labels depend on the host, as before.
static std::vector<CanalColumna> canales_columna (bool es_jetson01) {
    static const char* const etiquetas_jetson01[2] = {"SUDOESTE (555)", "SUDESTE (556)"};
    static const char* const etiquetas_resto[2]    = {"NORESTE (557)", "NOROESTE (558)"};
    std::vector<CanalColumna> canales;
    for (int indice = 0; indice < 2; ++indice) {
        std::map<int, std::vector<std::pair<int, int>>>::const_iterator it = g_column_rois.find(indice);
        if (it == g_column_rois.end()) continue;  // no valid polygon: this camera skips the column check
        // roi-columna is in the camera's 1920x1080 space: it is scaled into the camera's tile here, once.
        // The detector, the Azure crop and the ALIGN drawing all read canal.roi, so they share the mosaic polygon.
        std::vector<std::pair<int, int>> mosaic = roi_config_to_mosaic(it->second, indice, g_camera_count, 1920, 1080);
        if (mosaic.empty()) continue;  // invalid tile or polygon: this camera skips the column check
        CanalColumna canal;
        canal.indice = indice;
        for (size_t k = 0; k < mosaic.size(); ++k) {
            canal.roi.push_back(PuntoROI{mosaic[k].first, mosaic[k].second});
        }
        canal.etiqueta = es_jetson01 ? etiquetas_jetson01[indice] : etiquetas_resto[indice];
        canales.push_back(canal);
    }
    return canales;
}

// Bounding box of a column ROI: the crop sent to Azure. Shared by the normal path and ALIGN mode.
static void canal_bbox (const CanalColumna* canal, int& rx_min, int& ry_min, int& rx_max, int& ry_max) {
    int min_x = 1920, min_y = 1080, max_x = 0, max_y = 0;
    for (const auto& p : canal->roi) {
        if (p.x < min_x) min_x = p.x;
        if (p.y < min_y) min_y = p.y;
        if (p.x > max_x) max_x = p.x;
        if (p.y > max_y) max_y = p.y;
    }
    rx_min = min_x; ry_min = min_y; rx_max = max_x; ry_max = max_y;
}

// ---- ALIGN mode (ALIGN_MODE=1, see make test-align) ----
// Off by default: align_setup() runs only when ALIGN_MODE is on, and the normal path never reads this state.
static bool g_align_mode = false;
static std::string g_align_dir;
static GMainLoop *g_align_loop = NULL;
static AlignProgress g_align_progress;
static bool g_align_finished = false;        // set once the mosaic is written; later buffers do nothing
static bool g_align_no_frame_warned = false;

// Mosaic-space polygon of a column channel, as pairs for the align helpers.
static std::vector<std::pair<int, int>> canal_polygon_pairs (const CanalColumna* canal) {
    std::vector<std::pair<int, int>> poly;
    for (size_t k = 0; k < canal->roi.size(); ++k) poly.push_back(std::make_pair(canal->roi[k].x, canal->roi[k].y));
    return poly;
}

// Enables align mode for the column channels below camera_count that have a valid polygon. Others get a [ALIGN] warning.
static void align_setup (const std::string &dir, GMainLoop *main_loop, int camera_count) {
    g_align_mode = true;
    g_align_dir = dir;
    g_align_loop = main_loop;
    std::vector<int> expected;
    for (int indice = 0; indice < 2 && indice < camera_count; ++indice) {
        if (g_column_rois.count(indice)) expected.push_back(indice);
        else std::cout << "[ALIGN] WARNING CAMERA_" << (indice + 1) << ": no column polygon, no capture for it" << std::endl;
    }
    g_align_progress = AlignProgress(expected);
}

// Runs on the main loop (scheduled with g_idle_add, which is safe from the streaming thread): stops run_app so the process exits.
static gboolean align_quit_idle (gpointer user_data) {
    (void) user_data;
    if (g_align_loop) g_main_loop_quit(g_align_loop);
    return FALSE;
}

// Writes the ALIGN captures from this frame: per column channel the tile photo and the Azure crop, then, once every
// channel is done, the full mosaic with all ROIs. Called from the streaming thread for every buffer in align mode.
static void align_capture_frame (const std::vector<const CanalColumna*>& canales, uint8_t* frame_bgr_data, int pitch,
                                 int img_width, int img_height, bool es_jetson01) {
    if (g_align_finished) return;
    if (frame_bgr_data == NULL) {
        if (!g_align_no_frame_warned) {
            g_align_no_frame_warned = true;
            std::vector<int> pending = g_align_progress.pending();
            for (size_t i = 0; i < pending.size(); ++i) {
                std::cout << "[ALIGN] WARNING cam " << telemetry_camera_id(pending[i], es_jetson01) << ": no frame data, no capture yet" << std::endl;
            }
        }
        return;
    }

    int rows = 1, cols = 1;
    envcfg::tiler_grid(g_camera_count, rows, cols);
    for (size_t c = 0; c < canales.size(); ++c) {
        const CanalColumna* canal = canales[c];
        if (g_align_progress.is_finished(canal->indice)) continue;
        int cam_id = telemetry_camera_id(canal->indice, es_jetson01);

        // Tile photo: a copy of the camera's half of the mosaic, with its ROI polygon drawn on it (the probe buffer is read-only).
        AlignRect tile = align_tile_rect(canal->indice, rows, cols, img_width, img_height);
        std::vector<uint8_t> tile_bgr = align_copy_tile(frame_bgr_data, pitch, tile);
        if (tile_bgr.empty()) {
            std::cout << "[ALIGN] WARNING cam " << cam_id << ": tile outside the mosaic, no capture" << std::endl;
            g_align_progress.finish(canal->indice);
            continue;
        }
        align_draw_polygon(tile_bgr, tile.w, tile.h, align_polygon_to_tile(canal_polygon_pairs(canal), tile), 3);
        std::string tile_path = align_tile_path(g_align_dir, cam_id);
        guardar_jpeg_plano(tile_path, tile_bgr.data(), tile.w, tile.h, tile.w * 3, 0, 0, tile.w, tile.h);
        std::cout << "[ALIGN] wrote " << tile_path << " (tile ROI, cam " << cam_id << ")" << std::endl;

        // Azure image: the exact crop the normal path sends (same bbox, same pitch, no drawing).
        int rx_min, ry_min, rx_max, ry_max;
        canal_bbox(canal, rx_min, ry_min, rx_max, ry_max);
        std::string azure_path = align_azure_path(g_align_dir, cam_id);
        guardar_jpeg_plano(azure_path, frame_bgr_data, img_width, img_height, pitch, rx_min, ry_min, rx_max - rx_min, ry_max - ry_min);
        std::cout << "[ALIGN] wrote " << azure_path << " (azure crop, cam " << cam_id << ")" << std::endl;

        g_align_progress.finish(canal->indice);
    }
    if (!g_align_progress.complete()) return;

    // Every column channel is captured: the full mosaic with all column ROIs drawn.
    std::vector<uint8_t> mosaic = align_copy_tile(frame_bgr_data, pitch, AlignRect{0, 0, img_width, img_height});
    if (!mosaic.empty()) {
        for (size_t c = 0; c < canales.size(); ++c) {
            align_draw_polygon(mosaic, img_width, img_height, canal_polygon_pairs(canales[c]), 3);
        }
        std::string mosaic_path = align_mosaic_path(g_align_dir);
        guardar_jpeg_plano(mosaic_path, mosaic.data(), img_width, img_height, img_width * 3, 0, 0, img_width, img_height);
        std::cout << "[ALIGN] wrote " << mosaic_path << " (full mosaic, all column ROIs)" << std::endl;
    }

    g_align_finished = true;
    std::cout << "[ALIGN] done, files in " << g_align_dir << std::endl;
    g_idle_add(align_quit_idle, NULL);
}

static GstPadProbeReturn analytics_src_pad_buffer_probe (GstPad * pad, GstPadProbeInfo * info, gpointer u_data) {
    GstBuffer *buf = (GstBuffer *) info->data; GstMapInfo map;
    if (gst_buffer_map (buf, &map, GST_MAP_READ)) { 
        NvDsBatchMeta *batch_meta = gst_buffer_get_nvds_batch_meta (buf);
        if (!batch_meta) { gst_buffer_unmap (buf, &map); return GST_PAD_PROBE_OK; }

        uint8_t* frame_bgr_data = (uint8_t*)map.data;
        int pitch = 1920 * 3; int img_width = 1920; int img_height = 1080;
        unsigned long tiempo_actual = (unsigned long)time(NULL);

        char host[256] = {0};
        gethostname(host, 255); std::string name(host);
        bool es_jetson01 = (name.find("jetson01") != std::string::npos);

        // Column channels that exist in this pipeline (only cameras with a certified ROI).
        std::vector<CanalColumna> canales_todos = canales_columna(es_jetson01);
        std::vector<const CanalColumna*> canales;
        for (size_t c = 0; c < canales_todos.size(); ++c) {
            if (canales_todos[c].indice < g_camera_count) canales.push_back(&canales_todos[c]);
        }

        for (size_t c = 0; c < canales.size(); ++c) {
            if (ultimo_envio_columna[canales[c]->indice] == 0) ultimo_envio_columna[canales[c]->indice] = tiempo_actual;
        }

        if (tiempo_actual != ultimo_print_segundero) {
            ultimo_print_segundero = tiempo_actual;
            std::cout << "⏱️  [MONITOR EN VIVO 10s] Próximo envío -> ";
            for (size_t c = 0; c < canales.size(); ++c) {
                long r = (10 - (long)(tiempo_actual - ultimo_envio_columna[canales[c]->indice]));
                if (c > 0) std::cout << " | ";
                std::cout << "[" << canales[c]->etiqueta << ": " << (r < 0 ? 0 : r) << "s]";
            }
            std::cout << std::endl;
        }

        // ALIGN mode (make test-align): one capture per column camera from this frame, then the app exits.
        // Returns before PPE detection (its event snapshots go to /workspace/techint_epp/events), before the 10 s
        // column check, the cooldown gate, the buzzer and any Azure send.
        if (g_align_mode) {
            align_capture_frame(canales, frame_bgr_data, pitch, img_width, img_height, es_jetson01);
            gst_buffer_unmap(buf, &map);
            return GST_PAD_PROBE_OK;
        }

        // PPE detection runs for every camera, with or without a ROI.
        int idx_f = 0;
        for (NvDsFrameMetaList *l_frame = batch_meta->frame_meta_list; l_frame != NULL; l_frame = l_frame->next) {
            NvDsFrameMeta *frame_meta = (NvDsFrameMeta *) l_frame->data; if (!frame_meta) continue;
            int camara_index = (frame_meta->source_id == 0) ? (idx_f % g_camera_count) : frame_meta->source_id;
            int cam_id_operario = telemetry_camera_id(camara_index, es_jetson01);

            // Evaluate the whole frame once, and only when it has at least one object.
            bool frame_has_object = false;
            for (NvDsObjectMetaList *l_obj = frame_meta->obj_meta_list; l_obj != NULL && !frame_has_object; l_obj = l_obj->next) {
                frame_has_object = ((NvDsObjectMeta *) l_obj->data != NULL);
            }
            if (frame_has_object) {
                evaluar_detecciones_gabinete(cam_id_operario, frame_meta, frame_bgr_data, img_width, img_height, pitch);
            }
            idx_f++;
        }

        // Column check, once every 10 seconds per channel.
        for (size_t c = 0; c < canales.size(); ++c) {
            const CanalColumna* canal = canales[c];
            unsigned long &ultimo_envio = ultimo_envio_columna[canal->indice];
            if (tiempo_actual - ultimo_envio < 10) continue;
            ultimo_envio = tiempo_actual;

            int rx_min, ry_min, rx_max, ry_max;
            canal_bbox(canal, rx_min, ry_min, rx_max, ry_max);

            int cam_id = telemetry_camera_id(canal->indice, es_jetson01);
            int flag = 30;
            if (frame_bgr_data != NULL) {
                // Same polygon for the detector and for the photo crop (bbox of canal->roi).
                ResultadoColumna r = calcular_cambio_base_columna(canal->indice, frame_bgr_data, pitch, rx_min, ry_min, rx_max, ry_max,
                                                                  nullptr, &canal->roi);
                double delta = r.score;
                flag = r.obstruida ? 31 : 30;

                int mi_codigo_columna = (flag == 31) ? 5 : 6;
                std::cout << "📢 [REGLA COLUMNA] Cam: " << cam_id << " -> "
                          << (mi_codigo_columna == 5 ? "COLUMNA OBSTRUIDA (5)" : "COLUMNA NO OBSTRUIDA (6)")
                          << " | Delta: " << delta << std::endl;

                // Gate BEFORE the JPEG write: a blocked column event writes no snapshot and sends nothing.
                // Key = camera + constant 999 + column code (5 or 6). The 10 s sampling above is unchanged.
                int ventana = alert_cooldown_seconds();
                if (!alert_cooldown().allow_now(cam_id, 999, mi_codigo_columna, ventana)) {
                    std::cout << "  [COOLDOWN] Cam: " << cam_id << " | column code " << mi_codigo_columna
                              << " blocked (window " << ventana << " s)" << std::endl;
                    continue;
                }
                buzzer_notifier().notify(mi_codigo_columna);  // only code 5 (column obstructed) sounds

                char path_c[512];
                g_snprintf(path_c, sizeof(path_c), "/workspace/techint_epp/events/columna_%d.jpg", cam_id);
                guardar_jpeg_plano(path_c, frame_bgr_data, img_width, img_height, pitch, rx_min, ry_min, rx_max - rx_min, ry_max - ry_min);

                std::ifstream f_img(path_c, std::ios::binary); std::string base64_real = "";
                if (f_img.is_open()) {
                    std::vector<uint8_t> buffer((std::istreambuf_iterator<char>(f_img)), std::istreambuf_iterator<char>()); f_img.close();
                    base64_real = codificar_base64_probes(reinterpret_cast<const unsigned char*>(buffer.data()), buffer.size());
                }
                if (!base64_real.empty()) {
                    AzureIoTManager::enviar_telemetria_directa(cam_id, 999, mi_codigo_columna, base64_real, (flag == 31) ? 95 : 100);
                }
            }
        }

        gst_buffer_unmap(buf, &map);
    }
    return GST_PAD_PROBE_OK;
}
#endif // PROBES_HPP
