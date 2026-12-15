#ifndef PROBES_HPP
#define PROBES_HPP

#include <gst/gst.h>
#include <glib.h>
#include <iostream>
#include <algorithm>
#include <vector>
#include <opencv2/opencv.hpp> // >>> INCLUSIÓN CRÍTICA PARA EL RENDER HTML <<<
#include "gstnvdsmeta.h"
#include "guardar_jpeg.hpp"
#include "cooldown_manager.hpp"
#include "azure_iot_manager.hpp"

#define PRIMARY_GIE_PERSONAS_ID 1

// Codificador Base64 Binario Estándar RFC 4648
static std::string calcular_base64_puro(const std::vector<uchar>& buf_comprimido) {
    static const char matriz[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string salida;
    int val = 0, valb = -6;
    for (uchar c : buf_comprimido) {
        val = (val << 8) + c;
        valb += 8;
        while (valb >= 0) {
            salida.push_back(matriz[(val >> valb) & 0x3F]);
            valb -= 6;
        }
    }
    if (valb > -6) salida.push_back(matriz[((val << 8) >> (valb + 8)) & 0x3F]);
    while (salida.size() % 4) salida.push_back('=');
    return salida;
}

static GstPadProbeReturn
analytics_src_pad_buffer_probe (GstPad * pad, GstPadProbeInfo * info, gpointer u_data)
{
    GstBuffer *buf = (GstBuffer *) info->data;
    GstMapInfo map;
    if (gst_buffer_map (buf, &map, GST_MAP_READ)) {
        NvDsBatchMeta *batch_meta = gst_buffer_get_nvds_batch_meta (buf);
        if (!batch_meta) { gst_buffer_unmap (buf, &map); return GST_PAD_PROBE_OK; }

        uint8_t* frame_bgr_data = (uint8_t*)map.data;
        int pitch = 1920 * 3; int img_width = 1920; int img_height = 1080;

        for (NvDsFrameMetaList *l_frame = batch_meta->frame_meta_list; l_frame != NULL; l_frame = l_frame->next) {
            NvDsFrameMeta *frame_meta = (NvDsFrameMeta *) l_frame->data;
            int camara_id = frame_meta->pad_index;

            for (NvDsObjectMetaList *l_obj = frame_meta->obj_meta_list; l_obj != NULL; l_obj = l_obj->next) {
                NvDsObjectMeta *obj_meta = (NvDsObjectMeta *) l_obj->data;

                if (obj_meta->unique_component_id == PRIMARY_GIE_PERSONAS_ID) {
                    uint64_t object_id = obj_meta->object_id;
                    uint64_t hash_unicidad = (static_cast<uint64_t>(camara_id) << 32) | object_id;
                    
                    if (manager_cooldown.verificar_y_actualizar(camara_id, object_id)) {
                        int x = std::max(0, (int)obj_meta->rect_params.left); int y = std::max(0, (int)obj_meta->rect_params.top);
                        int w = std::min((int)obj_meta->rect_params.width, img_width - x); int h = std::min((int)obj_meta->rect_params.height, img_height - y);

                        if (w > 0 && h > 0 && frame_bgr_data != NULL) {
                            
                            // 1. Envolvemos el buffer BGR plano en una Matriz de OpenCV sin copiar memoria
                            cv::Mat frame_completo(img_height, img_width, CV_8UC3, frame_bgr_data, pitch);
                            
                            // 2. Extraemos el Crop/Recorte exacto del operario en memoria RAM
                            cv::Rect region_interes(x, y, w, h);
                            cv::Mat recorte_persona = frame_completo(region_interes);

                            // 3. COMPRESIÓN DE ARCHIVO EN RAM (Elegí el formato que uses en tu mail):
                            // Para usar PNG: cv::imencode(".png", recorte_persona, buf_comprimido);
                            // Para usar JPEG/JPG: cv::imencode(".jpg", recorte_persona, buf_comprimido);
                            std::vector<uchar> buf_comprimido;
                            cv::imencode(".jpg", recorte_persona, buf_comprimido); 

                            // 4. Generamos el Base64 legítimo del archivo comprimido
                            std::string base64_html_valido = calcular_base64_puro(buf_comprimido);

                            if (!base64_html_valido.empty()) {
                                std::cout << "\n>>> [RAM BASE64 OK] Generada cadena legítima para Render HTML de la Persona ID: " << object_id << std::endl;
                                
                                // 5. Enviamos a Azure el string Base64 puro listo para dibujar
                                AzureIoTManager::enviar_telemetria_directa(camara_id, object_id, frame_meta->frame_num, base64_html_valido);
                                std::cout << std::endl;
                            }
                        }
                    }
                }
            }
        }
        gst_buffer_unmap (buf, &map);
    }
    return GST_PAD_PROBE_OK;
}

#endif
