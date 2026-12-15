#ifndef PROBES_HPP
#define PROBES_HPP

#include <gst/gst.h>
#include <glib.h>
#include <algorithm>
#include <vector>               
#include <fstream>
#include "gstnvdsmeta.h"
#include "guardar_jpeg.hpp"
#include "cooldown_manager.hpp"
#include "base64.hpp"             

#define PRIMARY_GIE_PERSONAS_ID 1

class AzureIoTManager;

static GstPadProbeReturn
analytics_src_pad_buffer_probe (GstPad * pad, GstPadProbeInfo * info, gpointer u_data)
{
    GstBuffer *buf = (GstBuffer *) info->data; GstMapInfo map;
    if (gst_buffer_map (buf, &map, GST_MAP_READ)) {
        NvDsBatchMeta *batch_meta = gst_buffer_get_nvds_batch_meta (buf);
        if (!batch_meta) { gst_buffer_unmap (buf, &map); return GST_PAD_PROBE_OK; }

        uint8_t* frame_bgr_data = (uint8_t*)map.data;
        int pitch = 1920 * 3; int img_width = 1920; int img_height = 1080;
        
        bool se_detectaron_objetos_en_este_batch = false;

        for (NvDsFrameMetaList *l_frame = batch_meta->frame_meta_list; l_frame != NULL; l_frame = l_frame->next) {
            NvDsFrameMeta *frame_meta = (NvDsFrameMeta *) l_frame->data;
            if (!frame_meta) continue;
            
            int camara_id = frame_meta->source_id; 
            
            // Log de Keep-Alive controlado: Imprime un latido cada 100 frames vacíos por cada cámara para ver actividad
            if (frame_meta->frame_num % 100 == 0 && frame_meta->obj_meta_list == NULL) {
                std::cout << "🩺 [MONITOREO ACTIVO] Procesando video en RAM de Cámara ID " << camara_id << " | Frame Nro: " << frame_meta->frame_num << " | Buscando operarios..." << std::endl;
            }

            for (NvDsObjectMetaList *l_obj = frame_meta->obj_meta_list; l_obj != NULL; l_obj = l_obj->next) {
                NvDsObjectMeta *obj_meta = (NvDsObjectMeta *) l_obj->data;
                if (obj_meta && obj_meta->unique_component_id == PRIMARY_GIE_PERSONAS_ID && obj_meta->class_id == 0) {
                    
                    se_detectaron_objetos_en_este_batch = true;
                    uint64_t object_id = obj_meta->object_id;

                    bool sin_casco = false; 
                    bool con_casco = false;
                    bool manga_corta = false; 
                    bool manga_larga = false;

                    for (NvDsClassifierMetaList *l_claf = obj_meta->classifier_meta_list; l_claf != NULL; l_claf = l_claf->next) {
                        NvDsClassifierMeta *claf_meta = (NvDsClassifierMeta *) l_claf->data;
                        if (claf_meta->unique_component_id == 2) {
                            sin_casco = true;
                        } else {
                            con_casco = true;
                        }
                        
                        if (claf_meta->unique_component_id == 3) {
                            manga_corta = true;
                        } else {
                            manga_larga = true;
                        }
                    }

                    // 1. Auditoría Continua de Cabeza (Casco)
                    if (manager_cooldown.verificar_y_actualizar(camara_id, object_id * 10)) {
                        int cx = std::max(0, (int)obj_meta->rect_params.left); int cy = std::max(0, (int)obj_meta->rect_params.top);
                        int cw = std::min((int)obj_meta->rect_params.width, img_width - cx); int ch = std::min((int)obj_meta->rect_params.height, img_height - cy);
                        if (cw > 0 && ch > 0 && frame_bgr_data != NULL) {
                            std::string ts = manager_cooldown.obtener_timestamp_string();
                            std::string path = "/workspace/techint_epp/events/ALERTA_H_" + std::to_string(camara_id) + "_ID_" + std::to_string(object_id) + "_" + ts + ".jpg";
                            guardar_jpeg_plano(path, frame_bgr_data, img_width, img_height, pitch, cx, cy, cw, ch);
                            std::ifstream f(path, std::ios::binary);
                            if (f.is_open()) {
                                std::vector<uint8_t> b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()); f.close();
                                std::string base64_foto = calcular_base64_puro(b);
                                if (!base64_foto.empty()) {
                                    int flag_casco = sin_casco ? 10 : 20;
                                    AzureIoTManager::enviar_telemetria_directa(camara_id, object_id, flag_casco, base64_foto, false);
                                }
                            }
                        }
                    }

                    // 2. Auditoría Continua de Cuerpo (Mangas)
                    if (manager_cooldown.verificar_y_actualizar(camara_id, (object_id * 10) + 1)) {
                        int cx = std::max(0, (int)obj_meta->rect_params.left); int cy = std::max(0, (int)obj_meta->rect_params.top);
                        int cw = std::min((int)obj_meta->rect_params.width, img_width - cx); int ch = std::min((int)obj_meta->rect_params.height, img_height - cy);
                        if (cw > 0 && ch > 0 && frame_bgr_data != NULL) {
                            std::string ts = manager_cooldown.obtener_timestamp_string();
                            std::string path = "/workspace/techint_epp/events/ALERTA_V_" + std::to_string(camara_id) + "_ID_" + std::to_string(object_id) + "_" + ts + ".jpg";
                            guardar_jpeg_plano(path, frame_bgr_data, img_width, img_height, pitch, cx, cy, cw, ch);
                            std::ifstream f(path, std::ios::binary);
                            if (f.is_open()) {
                                std::vector<uint8_t> b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()); f.close();
                                std::string base64_foto = calcular_base64_puro(b);
                                if (!base64_foto.empty()) {
                                    int flag_mangas = manga_corta ? 11 : 21;
                                    AzureIoTManager::enviar_telemetria_directa(camara_id, object_id, flag_mangas, base64_foto, false);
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
