#ifndef REGLAS_LABORATORIO_HPP
#define REGLAS_LABORATORIO_HPP

#include <gst/gst.h>
#include <iostream>
#include <algorithm>
#include <vector>
#include <fstream>
#include "gstnvdsmeta.h"
#include "guardar_jpeg.hpp"
#include "cooldown_manager.hpp"
#include "azure_iot_manager.hpp"

static GstPadProbeReturn probe_laboratorio_video_real(GstPad *pad, GstPadProbeInfo *info, gpointer u_data) {
    GstBuffer *buf = (GstBuffer *)info->data; GstMapInfo map;
    if (!gst_buffer_map(buf, &map, GST_MAP_READ)) return GST_PAD_PROBE_OK;

    NvDsBatchMeta *batch_meta = gst_buffer_get_nvds_batch_meta(buf);
    if (!batch_meta) { gst_buffer_unmap(buf, &map); return GST_PAD_PROBE_OK; }

    uint8_t* frame_bgr_data = (uint8_t*)map.data;
    int pitch = 1920 * 3; int img_width = 1920; int img_height = 1080;

    for (NvDsFrameMetaList *l_frame = batch_meta->frame_meta_list; l_frame != NULL; l_frame = l_frame->next) {
        NvDsFrameMeta *frame_meta = (NvDsFrameMeta *)l_frame->data; if (!frame_meta) continue;

        for (NvDsObjectMetaList *l_obj = frame_meta->obj_meta_list; l_obj != NULL; l_obj = l_obj->next) {
            NvDsObjectMeta *obj_meta = (NvDsObjectMeta *)l_obj->data; if (!obj_meta) continue;

            float conf_detector = obj_meta->confidence * 100.0f;
            if (conf_detector < 35.0f) continue; // Filtro de sensibilidad de Siderca

            int mi_codigo_regla = 0;
            std::string msg_consola = "";
            std::string prefijo_archivo = "";

            // >>> DETECTOR DE CASCOS DE CHRISTIAN (UID 2) <<<
            if (obj_meta->unique_component_id == 2 && obj_meta->class_id == 1) {
                mi_codigo_regla = 2; msg_consola = "PERSONA SIN CASCO (2)";
                prefijo_archivo = "infraccion_sin_casco_ID_";
            }
            // >>> DETECTOR DE MANGAS DE CHRISTIAN (UID 3) <<<
            if (obj_meta->unique_component_id == 3 && obj_meta->class_id == 1) {
                mi_codigo_regla = 3; msg_consola = "PERSONA CON MANGAS CORTAS (3)";
                prefijo_archivo = "infraccion_mangas_cortas_ID_";
            }

            // Guardado automático y selectivo en el disco local
            if (mi_codigo_regla == 2 || mi_codigo_regla == 3) {
                std::cout << "🔍 [LABORATORIO] Cazada infracción -> " << msg_consola << " | Confianza: " << conf_detector << "%" << std::endl;

                if (manager_cooldown.verificar_y_actualizar(555, obj_meta->object_id)) {
                    int x_min = std::max(0, (int)obj_meta->rect_params.left);
                    int y_min = std::max(0, (int)obj_meta->rect_params.top);
                    int width = std::max(10, (int)obj_meta->rect_params.width);
                    int height = std::max(10, (int)obj_meta->rect_params.height);

                    char path_disco[512];
                    g_snprintf(path_disco, sizeof(path_disco), "/workspace/techint_epp/test_laboratorio/%s%lu.jpg", prefijo_archivo.c_str(), obj_meta->object_id);

                    // Volcamos la matriz de píxeles real al almacenamiento local como un JPEG legítimo
                    guardar_jpeg_plano(path_disco, frame_bgr_data, img_width, img_height, pitch, x_min, y_min, width, height);
                    std::cout << "  💾 📷 [DISCO OK] Foto real guardada: " << path_disco << std::endl;

                    // Lectura y despacho inmediato a la Logic App Premium
                    std::ifstream f_img(path_disco, std::ios::binary); std::string base64_real = "";
                    if (f_img.is_open()) {
                        std::vector<uint8_t> buffer((std::istreambuf_iterator<char>(f_img)), std::istreambuf_iterator<char>()); f_img.close();
                        base64_real = calcular_base64_puro(buffer);
                    }
                    int mapa_nube = (mi_codigo_regla == 2) ? 10 : 11;
                    if (!base64_real.empty()) {
                        AzureIoTManager::enviar_telemetria_directa(555, obj_meta->object_id, mapa_nube, base64_real, (int)conf_detector);
                    }
                }
            }
        }
    }
    gst_buffer_unmap(buf, &map);
    return GST_PAD_PROBE_OK;
}

#endif // REGLAS_LABORATORIO_HPP
