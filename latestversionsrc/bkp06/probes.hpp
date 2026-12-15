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
#include "analitica_columna.hpp"  

#define PRIMARY_GIE_PERSONAS_ID 1

// Candado global para proteger la salida en terminal
static std::mutex mt_consola;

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

            const std::vector<PuntoROI>& roi_actual = (camara_id == 0) ? ROI_CAM0 : ROI_CAM1;
            int rx_min, ry_min, rx_max, ry_max;
            obtener_limites_roi(roi_actual, rx_min, ry_min, rx_max, ry_max);

            bool persona_intercepta_roi = false;

            // --- BLOQUE 1: RECONOCIMIENTO Y CONTROL DE PERSONAL (EPP) ---
            for (NvDsObjectMetaList *l_obj = frame_meta->obj_meta_list; l_obj != NULL; l_obj = l_obj->next) {
                NvDsObjectMeta *obj_meta = (NvDsObjectMeta *) l_obj->data;

                if (obj_meta->unique_component_id == PRIMARY_GIE_PERSONAS_ID && obj_meta->class_id == 0) {
                    uint64_t object_id = obj_meta->object_id;
                    int px = (int)obj_meta->rect_params.left; int py = (int)obj_meta->rect_params.top;
                    int pw = (int)obj_meta->rect_params.width; int ph = (int)obj_meta->rect_params.height;

                    if (!(px + pw < rx_min || px > rx_max || py + ph < ry_min || py > ry_max)) {
                        persona_intercepta_roi = true;
                    }

                    // COMENTADO: Log de tracking continuo removido a petición
                    // std::cout << "[TRACKING] Evaluando Persona ID: " << object_id ... << std::endl;

                    bool sin_casco = false; bool manga_corta = false;
                    float prob_casco = 0.0f; float prob_manga = 0.0f;

                    for (NvDsClassifierMetaList *l_claf = obj_meta->classifier_meta_list; l_claf != NULL; l_claf = l_claf->next) {
                        NvDsClassifierMeta *claf_meta = (NvDsClassifierMeta *) l_claf->data;
                        for (NvDsLabelInfoList *l_label = claf_meta->label_info_list; l_label != NULL; l_label = l_label->next) {
                            NvDsLabelInfo *label_info = (NvDsLabelInfo *) l_label->data;
                            
                            // Evaluación SGIE Cascos (UID 2) -> Clase 1 (Infracción)
                            if (claf_meta->unique_component_id == 2 && label_info->result_class_id == 1) {
                                sin_casco = true; 
                                prob_casco = label_info->result_prob * 100.0f; // Pasar a formato %
                            }
                            // Evaluación SGIE Mangas (UID 3) -> Clase 1 (Infracción)
                            if (claf_meta->unique_component_id == 3 && label_info->result_class_id == 1) {
                                manga_corta = true;
                                prob_manga = label_info->result_prob * 100.0f; // Pasar a formato %
                            }
                        }
                    }

                    if (sin_casco || manga_corta) {
                        if (manager_cooldown.verificar_y_actualizar(camara_id, object_id)) {
                            
                            float prob_persona = obj_meta->confidence * 100.0f;

                            // Bloqueamos la consola temporalmente para imprimir la alarma limpia con porcentajes
                            std::lock_guard<std::mutex> bloqueo(mt_consola);
                            std::cout << "\n====================================================" << std::endl;
                            std::cout << "🚨 [ALARMA EPP DISPARADA] INFRACCIÓN EN DIRECTO" << std::endl;
                            std::cout << "🎥 Cámara ID: " << camara_id << " | 🆔 Persona ID: " << object_id << " (" << prob_persona << "%)" << std::endl;
                            if (sin_casco)   std::cout << "⚠️ Motivo: [NO TIENE CASCO PUESTO] - Confianza: " << prob_casco << "%" << std::endl;
                            if (manga_corta) std::cout << "⚠️ Motivo: [USA MANGA CORTA NO PERMITIDA] - Confianza: " << prob_manga << "%" << std::endl;
                            std::cout << "====================================================\n" << std::endl;

                            int cx = std::max(0, px); int cy = std::max(0, py);
                            int cw = std::min(pw, img_width - cx); int ch = std::min(ph, img_height - cy);
                            if (cw > 0 && ch > 0 && frame_bgr_data != NULL) {
                                std::string ts = manager_cooldown.obtener_timestamp_string();
                                std::string path = "/workspace/techint_epp/events/CAMARA_" + std::to_string(camara_id) + "_ID_" + std::to_string(object_id) + "_" + ts + ".jpg";
                                guardar_jpeg_plano(path, frame_bgr_data, img_width, img_height, pitch, cx, cy, cw, ch);
                                std::ifstream f(path, std::ios::binary);
                                if (f.is_open()) {
                                    std::vector<uint8_t> b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()); f.close();
                                    AzureIoTManager::enviar_telemetria_directa(camara_id, object_id, frame_meta->frame_num, calcular_base64_puro(b));
                                }
                            }
                        }
                    }
                }
            }

            // --- BLOQUE 2: ANALÍTICA DE FONDO (COLUMNA COBO IMPRESORA 3D) ---
            if (frame_bgr_data != NULL) {
                double cambio = calcular_cambio_base_columna(camara_id, frame_bgr_data, pitch, rx_min, ry_min, rx_max, ry_max);
                
                if (cambio > 35.0 && !persona_intercepta_roi) {
                    uint64_t objeto_estatico_id = 999; 
                    if (manager_cooldown.verificar_y_actualizar(camara_id, objeto_estatico_id)) {
                        
                        std::lock_guard<std::mutex> bloqueo(mt_consola);
                        std::cout << "\n====================================================" << std::endl;
                        std::cout << "🤖 [ALARMA COBO TECHINT] OBJETO DETECTADO EN COLUMNA 3D" << std::endl;
                        std::cout << "🎥 Cámara ID: " << camara_id << " | 📈 Cambio estructural: " << cambio << "%" << std::endl;
                        std::cout << "⚠️ Motivo: [Se apoyó un elemento externo sobre la base]" << std::endl;
                        std::cout << "====================================================\n" << std::endl;

                        std::string ts = manager_cooldown.obtener_timestamp_string();
                        std::string path = "/workspace/techint_epp/events/COLUMNA_3D_CAM_" + std::to_string(camara_id) + "_" + ts + ".jpg";
                        guardar_jpeg_plano(path, frame_bgr_data, img_width, img_height, pitch, rx_min, ry_min, (rx_max - rx_min), (ry_max - ry_min));
                        std::ifstream f(path, std::ios::binary);
                        if (f.is_open()) {
                            std::vector<uint8_t> b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()); f.close();
                            AzureIoTManager::enviar_telemetria_directa(camara_id, objeto_estatico_id, frame_meta->frame_num, calcular_base64_puro(b));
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
