#ifndef PROBES_HPP
#define PROBES_HPP

#include <gst/gst.h>
#include <glib.h>
#include <algorithm>
#include <vector>               
#include <fstream>
#include <cstring>
#include "gstnvdsmeta.h"
#include "analitica_columna.hpp"  
#include "guardar_jpeg.hpp"

#include "base64_utils.hpp"
#include "hardware_detector.hpp"
#include "analytics_columna_handler.hpp" // Inclusión de nuestro módulo limpio
#include "azure_iot_manager.hpp"
#include "cooldown_manager.hpp"
#include "epp_processor.hpp" 

static unsigned long ultimo_envio_columna_cam0 = 0;
static unsigned long ultimo_envio_columna_cam1 = 0;
static unsigned long ultimo_print_segundero = 0;

static GstPadProbeReturn analytics_src_pad_buffer_probe (GstPad * pad, GstPadProbeInfo * info, gpointer u_data) {
    GstBuffer *buf = (GstBuffer *) info->data; GstMapInfo map;
    if (gst_buffer_map (buf, &map, GST_MAP_READ)) { 
        NvDsBatchMeta *batch_meta = gst_buffer_get_nvds_batch_meta (buf);
        if (!batch_meta) { gst_buffer_unmap (buf, &map); return GST_PAD_PROBE_OK; }

        uint8_t* frame_bgr_data = (uint8_t*)map.data;
        int pitch = 1920 * 3; int img_width = 1920; int img_height = 1080;
        unsigned long tiempo_actual = (unsigned long)time(NULL);

        InfoEquipo eq = detectar_hardware_y_camaras();

        std::vector<PuntoROI> roi_actual_0 = eq.es_jetson01 ? std::vector<PuntoROI>{{1120, 465}, {1240, 380}, {1450, 485}, {1330, 580}} : std::vector<PuntoROI>{{405, 380}, {585, 270}, {715, 335}, {515, 460}};
        std::vector<PuntoROI> roi_actual_1 = eq.es_jetson01 ? std::vector<PuntoROI>{{465, 475}, {675, 400}, {775, 480}, {555, 580}} : std::vector<PuntoROI>{{1300, 200}, {1550, 150}, {1650, 240}, {1400, 310}};

        if (ultimo_envio_columna_cam0 == 0) ultimo_envio_columna_cam0 = tiempo_actual;
        if (ultimo_envio_columna_cam1 == 0) ultimo_envio_columna_cam1 = tiempo_actual;

        // Invocamos la extracción limpia del ROI de hardware modularizado
        bool roi_obstruido_cam0 = false;
        bool roi_obstruido_cam1 = false;
        extraer_estado_roi_nativo(batch_meta, roi_obstruido_cam0, roi_obstruido_cam1);

        if (tiempo_actual != ultimo_print_segundero) {
            ultimo_print_segundero = tiempo_actual;
            long r0 = (10 - (long)(tiempo_actual - ultimo_envio_columna_cam0));
            long r1 = (10 - (long)(tiempo_actual - ultimo_envio_columna_cam1));
            std::cout << "⏱️  [MONITOR ROI HARDWARE 10s] Próximo análisis -> [" << eq.log_tag0 << ": " << (r0 < 0 ? 0 : r0) << "s] | [" << eq.log_tag1 << ": " << (r1 < 0 ? 0 : r1) << "s]" << std::endl;
        }

        int idx_f = 0;
        for (NvDsFrameMetaList *l_frame = batch_meta->frame_meta_list; l_frame != NULL; l_frame = l_frame->next) {
            NvDsFrameMeta *frame_meta = (NvDsFrameMeta *) l_frame->data; if (!frame_meta) continue;
            int camara_id = (frame_meta->source_id == 0) ? (idx_f % 2) : frame_meta->source_id; 
            int cam_id_operario = (camara_id == 0) ? eq.cam_id_0 : eq.cam_id_1;

            for (NvDsObjectMetaList *l_obj = frame_meta->obj_meta_list; l_obj != NULL; l_obj = l_obj->next) {
                NvDsObjectMeta *obj_meta = (NvDsObjectMeta *) l_obj->data;
                if (obj_meta) {
                    evaluar_detecciones_gabinete(cam_id_operario, frame_meta, frame_bgr_data, img_width, img_height, pitch);
                }
            }
            idx_f++;
        }

        // >>> CANAL 0: Cam 555 / 557 <<<
        if (tiempo_actual - ultimo_envio_columna_cam0 >= 10) {
            ultimo_envio_columna_cam0 = tiempo_actual;
            int rx_min, ry_min, rx_max, ry_max;
            int min_x = 1920, min_y = 1080, max_x = 0, max_y = 0;
            for (const auto& p : roi_actual_0) {
                if (p.x < min_x) min_x = p.x; if (p.y < min_y) min_y = p.y;
                if (p.x > max_x) max_x = p.x; if (p.y > max_y) max_y = p.y;
            }
            rx_min = min_x; ry_min = min_y; rx_max = max_x; ry_max = max_y;

            int mi_codigo_columna = roi_obstruido_cam0 ? 5 : 6;
            std::cout << "📢 [HARDWARE STATUS] Cam " << eq.cam_id_0 << " -> " << (mi_codigo_columna == 5 ? "COLUMNA OBSTRUIDA (5)" : "COLUMNA NO OBSTRUIDA (6)") << std::endl;

            if (roi_obstruido_cam0 && frame_bgr_data != NULL) {
                char path_c0[512];
                g_snprintf(path_c0, sizeof(path_c0), "/workspace/techint_epp/events/columna_%d.jpg", eq.cam_id_0);
                guardar_jpeg_plano(path_c0, frame_bgr_data, img_width, img_height, pitch, rx_min, ry_min, rx_max - rx_min, ry_max - ry_min);
                
                std::ifstream f_img(path_c0, std::ios::binary); std::string base64_real = "";
                if (f_img.is_open()) {
                    std::vector<uint8_t> buffer((std::istreambuf_iterator<char>(f_img)), std::istreambuf_iterator<char>()); f_img.close();
                    base64_real = codificar_base64_probes(reinterpret_cast<const unsigned char*>(buffer.data()), buffer.size());
                }
                if (!base64_real.empty()) {
                    AzureIoTManager::enviar_telemetria_directa(eq.cam_id_0, 999, mi_codigo_columna, base64_real, 95);
                }
            }
        }

        // >>> CANAL 1: Cam 556 / 558 <<<
        if (tiempo_actual - ultimo_envio_columna_cam1 >= 10) {
            ultimo_envio_columna_cam1 = tiempo_actual;
            int rx_min, ry_min, rx_max, ry_max;
            int min_x = 1920, min_y = 1080, max_x = 0, max_y = 0;
            for (const auto& p : roi_actual_1) {
                if (p.x < min_x) min_x = p.x; if (p.y < min_y) min_y = p.y;
                if (p.x > max_x) max_x = p.x; if (p.y > max_y) max_y = p.y;
            }
            rx_min = min_x; ry_min = min_y; rx_max = max_x; ry_max = max_y;

            int mi_codigo_columna = roi_obstruido_cam1 ? 5 : 6;
            std::cout << "📢 [HARDWARE STATUS] Cam " << eq.cam_id_1 << " -> " << (mi_codigo_columna == 5 ? "COLUMNA OBSTRUIDA (5)" : "COLUMNA NO OBSTRUIDA (6)") << std::endl;

            if (roi_obstruido_cam1 && frame_bgr_data != NULL) {
                char path_c1[512];
                g_snprintf(path_c1, sizeof(path_c1), "/workspace/techint_epp/events/columna_%d.jpg", eq.cam_id_1);
                guardar_jpeg_plano(path_c1, frame_bgr_data, img_width, img_height, pitch, rx_min, ry_min, rx_max - rx_min, ry_max - ry_min);
                
                std::ifstream f_img(path_c1, std::ios::binary); std::string base64_real = "";
                if (f_img.is_open()) {
                    std::vector<uint8_t> buffer((std::istreambuf_iterator<char>(f_img)), std::istreambuf_iterator<char>()); f_img.close();
                    base64_real = codificar_base64_probes(reinterpret_cast<const unsigned char*>(buffer.data()), buffer.size());
                }
                if (!base64_real.empty()) {
                    AzureIoTManager::enviar_telemetria_directa(eq.cam_id_1, 999, mi_codigo_columna, base64_real, 95);
                }
            }
        }

        gst_buffer_unmap(buf, &map); 
    }
    return GST_PAD_PROBE_OK;
}
#endif // PROBES_HPP
