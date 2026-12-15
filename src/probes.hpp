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

        // >>> SANADO NATIVO CORREGIDO: Buffer de texto array real [256] para gethostname <<<
        char host[256] = {0};
        gethostname(host, 255); std::string name(host);
        bool es_jetson01 = (name.find("jetson01") != std::string::npos);

        int cam_id_0 = es_jetson01 ? 557 : 557;
        int cam_id_1 = es_jetson01 ? 558 : 558;
        
        std::string log_tag0 = es_jetson01 ? "SUDOESTE (555)" : "NORESTE (557)";
        std::string log_tag1 = es_jetson01 ? "SUDESTE (556)" : "NOROESTE (558)";

        std::vector<PuntoROI> roi_actual_0 = es_jetson01 ? std::vector<PuntoROI>{{1120, 465}, {1240, 380}, {1450, 485}, {1330, 580}} : std::vector<PuntoROI>{{405, 380}, {585, 270}, {715, 335}, {515, 460}};
        std::vector<PuntoROI> roi_actual_1 = es_jetson01 ? std::vector<PuntoROI>{{465, 475}, {675, 400}, {775, 480}, {555, 580}} : std::vector<PuntoROI>{{1300, 200}, {1550, 150}, {1650, 240}, {1400, 310}};

        if (ultimo_envio_columna_cam0 == 0) ultimo_envio_columna_cam0 = tiempo_actual;
        if (ultimo_envio_columna_cam1 == 0) ultimo_envio_columna_cam1 = tiempo_actual;

        if (tiempo_actual != ultimo_print_segundero) {
            ultimo_print_segundero = tiempo_actual;
            long r0 = (10 - (long)(tiempo_actual - ultimo_envio_columna_cam0));
            long r1 = (10 - (long)(tiempo_actual - ultimo_envio_columna_cam1));
            std::cout << "⏱️  [MONITOR EN VIVO 10s] Próximo envío -> [" << log_tag0 << ": " << (r0 < 0 ? 0 : r0) << "s] | [" << log_tag1 << ": " << (r1 < 0 ? 0 : r1) << "s]" << std::endl;
        }

        int idx_f = 0;
        for (NvDsFrameMetaList *l_frame = batch_meta->frame_meta_list; l_frame != NULL; l_frame = l_frame->next) {
            NvDsFrameMeta *frame_meta = (NvDsFrameMeta *) l_frame->data; if (!frame_meta) continue;
            int camara_id = (frame_meta->source_id == 0) ? (idx_f % 2) : frame_meta->source_id; 
            int cam_id_operario = (camara_id == 0) ? cam_id_0 : cam_id_1;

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

            int flag = 30; 
            if (frame_bgr_data != NULL) {
                double delta = calcular_cambio_base_columna(0, frame_bgr_data, pitch, rx_min, ry_min, rx_max, ry_max);
                if (delta > 0.5 && delta < 25.0) flag = 31; 
                
                int mi_codigo_columna = (flag == 31) ? 5 : 6;
                std::cout << "📢 [REGLA COLUMNA] Cam: " << cam_id_0 << " -> " 
                          << (mi_codigo_columna == 5 ? "COLUMNA OBSTRUIDA (5)" : "COLUMNA NO OBSTRUIDA (6)") 
                          << " | Delta: " << delta << std::endl;

                char path_c0[512];
                g_snprintf(path_c0, sizeof(path_c0), "/workspace/techint_epp/events/columna_%d.jpg", cam_id_0);
                guardar_jpeg_plano(path_c0, frame_bgr_data, img_width, img_height, pitch, rx_min, ry_min, rx_max - rx_min, ry_max - ry_min);
                
                std::ifstream f_img(path_c0, std::ios::binary); std::string base64_real = "";
                if (f_img.is_open()) {
                    std::vector<uint8_t> buffer((std::istreambuf_iterator<char>(f_img)), std::istreambuf_iterator<char>()); f_img.close();
                    base64_real = codificar_base64_probes(reinterpret_cast<const unsigned char*>(buffer.data()), buffer.size());
                }
                if (!base64_real.empty()) {
                    AzureIoTManager::enviar_telemetria_directa(cam_id_0, 999, mi_codigo_columna, base64_real, (flag == 31) ? 95 : 100);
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

            int flag = 30;
            if (frame_bgr_data != NULL) {
                double delta = calcular_cambio_base_columna(1, frame_bgr_data, pitch, rx_min, ry_min, rx_max, ry_max);
                if (delta > 0.5 && delta < 25.0) flag = 31;
                
                int mi_codigo_columna = (flag == 31) ? 5 : 6;
                std::cout << "📢 [REGLA COLUMNA] Cam: " << cam_id_1 << " -> " 
                          << (mi_codigo_columna == 5 ? "COLUMNA OBSTRUIDA (5)" : "COLUMNA NO OBSTRUIDA (6)") 
                          << " | Delta: " << delta << std::endl;

                char path_c1[512];
                g_snprintf(path_c1, sizeof(path_c1), "/workspace/techint_epp/events/columna_%d.jpg", cam_id_1);
                guardar_jpeg_plano(path_c1, frame_bgr_data, img_width, img_height, pitch, rx_min, ry_min, rx_max - rx_min, ry_max - ry_min);
                
                std::ifstream f_img(path_c1, std::ios::binary); std::string base64_real = "";
                if (f_img.is_open()) {
                    std::vector<uint8_t> buffer((std::istreambuf_iterator<char>(f_img)), std::istreambuf_iterator<char>()); f_img.close();
                    base64_real = codificar_base64_probes(reinterpret_cast<const unsigned char*>(buffer.data()), buffer.size());
                }
                if (!base64_real.empty()) {
                    AzureIoTManager::enviar_telemetria_directa(cam_id_1, 999, mi_codigo_columna, base64_real, (flag == 31) ? 95 : 100);
                }
            }
        }

        gst_buffer_unmap(buf, &map); 
    }
    return GST_PAD_PROBE_OK;
}
#endif // PROBES_HPP
