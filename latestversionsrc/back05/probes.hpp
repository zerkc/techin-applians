#ifndef PROBES_HPP
#define PROBES_HPP

#include <gst/gst.h>
#include <glib.h>
#include <iostream>
#include <fstream>              
#include <algorithm>
#include <vector>               
#include "gstnvdsmeta.h"
#include "guardar_jpeg.hpp"
#include "cooldown_manager.hpp"
#include "azure_iot_manager.hpp" 

#define PRIMARY_GIE_PERSONAS_ID 1

// Codificador Base64 Binario Estándar RFC 4648
static std::string calcular_base64_puro(const std::vector<uint8_t>& buf_comprimido) {
    static const char matriz[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string salida;
    int val = 0, valb = -6;
    for (uint8_t c : buf_comprimido) {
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

                // Validamos que sea una Persona del PGIE principal
                if (obj_meta->unique_component_id == PRIMARY_GIE_PERSONAS_ID && obj_meta->class_id == 0) {
                    uint64_t object_id = obj_meta->object_id;
                    
                    // Log continuo en pantalla para seguimiento del tracker
                    std::cout << "[TRACKING] Evaluando Persona ID: " << object_id << " en Cámara: " << camara_id << " (Frame: " << frame_meta->frame_num << ")" << std::endl;

                    // Inicializar banderas de condición EPP
                    bool sin_casco = false;
                    bool manga_corta = false;

                    // Recorrer clasificadores secundarios (SGIEs anexados al objeto)
                    for (NvDsClassifierMetaList *l_claf = obj_meta->classifier_meta_list; l_claf != NULL; l_claf = l_claf->next) {
                        NvDsClassifierMeta *claf_meta = (NvDsClassifierMeta *) l_claf->data;
                        
                        for (NvDsLabelInfoList *l_label = claf_meta->label_info_list; l_label != NULL; l_label = l_label->next) {
                            NvDsLabelInfo *label_info = (NvDsLabelInfo *) l_label->data;

                            // Evaluación SGIE Cascos (Componente ID 2)
                            if (claf_meta->unique_component_id == 2 && label_info->result_class_id == 1) {
                                sin_casco = true; 
                            }
                            // Evaluación SGIE Mangas (Componente ID 3)
                            if (claf_meta->unique_component_id == 3 && label_info->result_class_id == 1) {
                                manga_corta = true;
                            }
                        }
                    }

                    // >>> FILTRO ESTRICTO DE SEGURIDAD <<<
                    // Solo entramos al bloque de envío si existe una infracción activa
                    if (sin_casco || manga_corta) {
                        
                        if (manager_cooldown.verificar_y_actualizar(camara_id, object_id)) {
                            
                            // Visualización de Alarma por Pantalla con Iconos
                            std::cout << "\n====================================================" << std::endl;
                            std::cout << "🚨 [ALARMA EPP DISPARADA] INFRACCIÓN EN DIRECTO" << std::endl;
                            std::cout << "🎥 Cámara ID: " << camara_id << " | 🆔 Persona ID: " << object_id << std::endl;
                            if (sin_casco)   std::cout << "⚠️ Motivo: [NO TIENE CASCO PUESTO]" << std::endl;
                            if (manga_corta) std::cout << "⚠️ Motivo: [USA MANGA CORTA NO PERMITIDA]" << std::endl;
                            std::cout << "====================================================\n" << std::endl;

                            int x = std::max(0, (int)obj_meta->rect_params.left); int y = std::max(0, (int)obj_meta->rect_params.top);
                            int w = std::min((int)obj_meta->rect_params.width, img_width - x); int h = std::min((int)obj_meta->rect_params.height, img_height - y);

                            if (w > 0 && h > 0 && frame_bgr_data != NULL) {
                                std::string ts_string = manager_cooldown.obtener_timestamp_string();
                                std::string path_crop = "/workspace/techint_epp/events/CAMARA_" + std::to_string(camara_id) + 
                                                        "_ID_" + std::to_string(object_id) + "_" + ts_string + ".jpg";
                                
                                // Guarda el archivo JPG de la infracción en el disco
                                guardar_jpeg_plano(path_crop, frame_bgr_data, img_width, img_height, pitch, x, y, w, h);

                                // Lee el archivo JPG binario desde el disco
                                std::ifstream archivo_jpg(path_crop, std::ios::binary);
                                if (archivo_jpg.is_open()) {
                                    std::vector<uint8_t> buffer_archivo((std::istreambuf_iterator<char>(archivo_jpg)), std::istreambuf_iterator<char>());
                                    archivo_jpg.close();

                                    // Genera la cadena de texto Base64 Cruda
                                    std::string base64_html_valido = calcular_base64_puro(buffer_archivo);

                                    if (!base64_html_valido.empty()) {
                                        // Envía la telemetría limpia a Azure únicamente para las alarmas
                                        AzureIoTManager::enviar_telemetria_directa(camara_id, object_id, frame_meta->frame_num, base64_html_valido);
                                    }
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

#endif
