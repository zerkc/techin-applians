#ifndef PROBES_HPP
#define PROBES_HPP

#include <gst/gst.h>
#include <glib.h>
#include <iostream>
#include <fstream>              
#include <algorithm>
#include <vector>               
#include <mutex>                 
#include "gstnvdsmeta.h"
#include "guardar_jpeg.hpp"
#include "cooldown_manager.hpp"
#include "azure_iot_manager.hpp" 
#include "base64.hpp"             

#define PRIMARY_GIE_PERSONAS_ID 1
static std::mutex mt_consola;
static uint64_t ticks_locales = 0;

static GstPadProbeReturn
analytics_src_pad_buffer_probe (GstPad * pad, GstPadProbeInfo * info, gpointer u_data)
{
    GstBuffer *buf = (GstBuffer *) info->data; GstMapInfo map;
    if (gst_buffer_map (buf, &map, GST_MAP_READ)) {
        NvDsBatchMeta *batch_meta = gst_buffer_get_nvds_batch_meta (buf);
        if (!batch_meta) { gst_buffer_unmap (buf, &map); return GST_PAD_PROBE_OK; }

        uint8_t* frame_bgr_data = (uint8_t*)map.data;
        int pitch = 1920 * 3; int img_width = 1920; int img_height = 1080;

        for (NvDsFrameMetaList *l_frame = batch_meta->frame_meta_list; l_frame != NULL; l_frame = l_frame->next) {
            NvDsFrameMeta *frame_meta = (NvDsFrameMeta *) l_frame->data;
            if (!frame_meta) continue;
            
            int camara_id = frame_meta->pad_index; 

            ticks_locales++;
            if (ticks_locales % 150 == 0) {
                std::lock_guard<std::mutex> bloqueo(mt_consola);
                std::cout << "🔄 [SISTEMA EN PRUEBA] Monitoreando Canal Lógico: " << camara_id << std::endl;
            }

            for (NvDsObjectMetaList *l_obj = frame_meta->obj_meta_list; l_obj != NULL; l_obj = l_obj->next) {
                NvDsObjectMeta *obj_meta = (NvDsObjectMeta *) l_obj->data;
                if (obj_meta->unique_component_id == PRIMARY_GIE_PERSONAS_ID && obj_meta->class_id == 0) {
                    
                    uint64_t object_id = obj_meta->object_id;

                    // >>> DESACTIVAMOS LA ALARMA TEMPORALMENTE <<<
                    // Dispara directo con detectar a cualquier operario y superar el cooldown
                    if (manager_cooldown.verificar_y_actualizar(camara_id, object_id)) {
                        
                        std::lock_guard<std::mutex> bloqueo(mt_consola);
                        std::cout << "\n====================================================" << std::endl;
                        std::cout << "💚 [TEST CAPTURA] DETECTADA PERSONA EN PLANTA" << std::endl;
                        std::cout << "🎥 Cámara ID: " << camara_id << " | 🆔 Persona ID: " << object_id << std::endl;
                        std::cout << "📸 Enviando captura nítida de prueba a Azure..." << std::endl;
                        std::cout << "====================================================\n" << std::endl;

                        int cx = std::max(0, (int)obj_meta->rect_params.left); int cy = std::max(0, (int)obj_meta->rect_params.top);
                        int cw = std::min((int)obj_meta->rect_params.width, img_width - cx); int ch = std::min((int)obj_meta->rect_params.height, img_height - cy);
                        
                        if (cw > 0 && ch > 0 && frame_bgr_data != NULL) {
                            std::string ts = manager_cooldown.obtener_timestamp_string();
                            std::string path = "/workspace/techint_epp/events/TEST_CAMARA_" + std::to_string(camara_id) + "_ID_" + std::to_string(object_id) + "_" + ts + ".jpg";
                            
                            // Guarda en disco de forma segura a calidad 100% nítida
                            guardar_jpeg_plano(path, frame_bgr_data, img_width, img_height, pitch, cx, cy, cw, ch);
                            
                            // Reabre el archivo para pasarlo en Base64 crudo legítimo
                            std::ifstream f(path, std::ios::binary);
                            if (f.is_open()) {
                                std::vector<uint8_t> b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()); f.close();
                                std::string base64_html = calcular_base64_puro(b);
                                if (!base64_html.empty()) {
                                    AzureIoTManager::enviar_telemetria_directa(camara_id, object_id, frame_meta->frame_num, base64_html);
                                }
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

#endif // PROBES_HPP
