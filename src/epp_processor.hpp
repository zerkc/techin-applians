#ifndef EPP_PROCESSOR_HPP
#define EPP_PROCESSOR_HPP

#include <gst/gst.h>
#include <iostream>
#include <algorithm>
#include <string>
#include <fstream>
#include <vector>
#include <cmath>
#include "gstnvdsmeta.h"
#include "nvbufsurface.h"
#include "nvbufsurftransform.h"
#include "guardar_jpeg.hpp"
#include "cooldown_manager.hpp"
#include "azure_iot_manager.hpp"

struct AccesorioDetectado {
    int componente_id;
    int class_id;
    float confidence;
    int left;
    int top;
    int right;
    int bottom;
};

static bool evaluar_interseccion_flexible(int p_left, int p_top, int p_right, int p_bottom, const AccesorioDetectado& acc) {
    int x_left = std::max(p_left, acc.left);
    int y_top = std::max(p_top, acc.top);
    int x_right = std::min(p_right, acc.right);
    int y_bottom = std::min(p_bottom, acc.bottom);
    return (x_right >= x_left && y_bottom >= y_top);
}

static void evaluar_detecciones_gabinete(int camara_id, NvDsFrameMeta *frame_meta, uint8_t* frame_bgr_data, int img_width, int img_height, int pitch) {
    if (!frame_meta || !frame_bgr_data) return;

    std::vector<AccesorioDetectado> lista_accesorios;

    // PASO 1: Recolectamos accesorios humanos (Componentes 2 y 3) y apagamos su dibujo de hardware defectuoso
    for (NvDsObjectMetaList *l_obj = frame_meta->obj_meta_list; l_obj != NULL; l_obj = l_obj->next) {
        NvDsObjectMeta *obj_meta = (NvDsObjectMeta *) l_obj->data;
        if (!obj_meta) continue;

        if (obj_meta->unique_component_id == 2 || obj_meta->unique_component_id == 3) {
            AccesorioDetectado acc;
            acc.componente_id = obj_meta->unique_component_id;
            acc.class_id = obj_meta->class_id;
            acc.confidence = obj_meta->confidence * 100.0f;
            acc.left = (int)obj_meta->rect_params.left;
            acc.top = (int)obj_meta->rect_params.top;
            acc.right = acc.left + (int)obj_meta->rect_params.width;
            acc.bottom = acc.top + (int)obj_meta->rect_params.height;
            lista_accesorios.push_back(acc);
            
            // >>> PURGA CROMÁTICA DE HARDWARE: Apagamos el borde del objeto secundario para que no tire la viga roja de lado a lado <<<
            obj_meta->rect_params.border_width = 0;
            obj_meta->rect_params.border_color = {0.0, 0.0, 0.0, 0.0};
            obj_meta->rect_params.has_bg_color = 0;

            if (obj_meta->text_params.display_text != NULL) {
                free(obj_meta->text_params.display_text); obj_meta->text_params.display_text = NULL;
            }
        }
    }

    // PASO 2: Procesamos el trackeo de operarios legítimos (Componente 1, Clase 0)
    for (NvDsObjectMetaList *l_obj = frame_meta->obj_meta_list; l_obj != NULL; l_obj = l_obj->next) {
        NvDsObjectMeta *obj_meta = (NvDsObjectMeta *) l_obj->data;
        if (!obj_meta) continue;

        if (obj_meta->unique_component_id == 1 && obj_meta->class_id == 0) {
            float conf_persona = obj_meta->confidence * 100.0f;
            if (conf_persona < 15.0f) continue;

            uint64_t track_id_operario = obj_meta->object_id;
            
            // Forzamos un borde fino de 1px rojo/verde nativo reglamentario sobre la persona trackeada
            obj_meta->rect_params.border_width = 1;

            if (obj_meta->text_params.display_text != NULL) {
                free(obj_meta->text_params.display_text); obj_meta->text_params.display_text = NULL;
            }

            int p_left = (int)obj_meta->rect_params.left;
            int p_top = (int)obj_meta->rect_params.top;
            int p_right = p_left + (int)obj_meta->rect_params.width;
            int p_bottom = p_top + (int)obj_meta->rect_params.height;

            for (const auto& acc : lista_accesorios) {
                if (evaluar_interseccion_flexible(p_left, p_top, p_right, p_bottom, acc)) {
                    
                    int mi_codigo_regla = 0;
                    std::string msg_consola = "";

                    if (acc.componente_id == 2) { 
                        if (acc.class_id == 0) { mi_codigo_regla = 1; msg_consola = "PERSONA CON CASCO"; }
                        else if (acc.class_id == 1) { mi_codigo_regla = 2; msg_consola = "PERSONA SIN CASCO"; }
                    }
                    else if (acc.componente_id == 3) { 
                        if (acc.class_id == 0) { mi_codigo_regla = 4; msg_consola = "PERSONA CON MANGAS LARGAS"; }
                        else if (acc.class_id == 1) { mi_codigo_regla = 3; msg_consola = "PERSONA CON MANGAS CORTAS"; }
                    }

                    if (mi_codigo_regla >= 1 && mi_codigo_regla <= 4) {
                        std::cout << "🔍 [REGLA COMPILADA] Cam: " << camara_id << " | ID Operario: " << track_id_operario 
                                  << " -> " << msg_consola << " | Conf: " << acc.confidence << "%" << std::endl;

                        if (manager_cooldown.verificar_y_actualizar(camara_id, track_id_operario)) {
                            std::string path_event = "/workspace/techint_epp/events/operario_" + std::to_string(track_id_operario) + ".jpg";
                            
                            int margen_contexto = 60;
                            int x_min = std::max(0, p_left - margen_contexto); 
                            int y_min = std::max(0, p_top - margen_contexto);
                            int p_right_ampliado = std::min(img_width, p_right + margen_contexto);
                            int p_bottom_ampliado = std::min(img_height, p_bottom + margen_contexto);
                            int width = p_right_ampliado - x_min; 
                            int height = p_bottom_ampliado - y_min;

                            guardar_jpeg_plano(path_event, frame_bgr_data, img_width, img_height, pitch, x_min, y_min, width, height);

                            std::ifstream f_img(path_event, std::ios::binary); std::string base64_real = "";
                            if (f_img.is_open()) {
                                std::vector<uint8_t> buffer((std::istreambuf_iterator<char>(f_img)), std::istreambuf_iterator<char>()); f_img.close();
                                base64_real = codificar_base64_probes(reinterpret_cast<const unsigned char*>(buffer.data()), buffer.size());
                            }
                            
                            int mapa_nube = (mi_codigo_regla == 1) ? 20 : (mi_codigo_regla == 2) ? 10 : (mi_codigo_regla == 3) ? 11 : 21;
                            if (!base64_real.empty()) {
                                AzureIoTManager::enviar_telemetria_directa(camara_id, track_id_operario, mapa_nube, base64_real, (int)acc.confidence);
                            }
                        }
                    }
                }
            }
        }
    }
}

#endif // EPP_PROCESSOR_HPP
