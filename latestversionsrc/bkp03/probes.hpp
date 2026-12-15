#ifndef PROBES_HPP
#define PROBES_HPP

#include <gst/gst.h>
#include <glib.h>
#include <iostream>
#include <algorithm>
#include <vector>
#include "gstnvdsmeta.h"
#include "guardar_jpeg.hpp"

#define PRIMARY_GIE_PERSONAS_ID 1

static std::vector<uint64_t> lista_infracciones_guardadas;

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

                // FILTRO DIRECTO: Si es una persona, se guarda de una
                if (obj_meta->unique_component_id == PRIMARY_GIE_PERSONAS_ID) {
                    uint64_t object_id = obj_meta->object_id;
                    
                    // Clave única combinando ID de cámara + ID de objeto del tracker
                    uint64_t hash_unicidad = (static_cast<uint64_t>(camara_id) << 32) | object_id;
                    
                    auto it = std::find(lista_infracciones_guardadas.begin(), lista_infracciones_guardadas.end(), hash_unicidad);
                    if (it == lista_infracciones_guardadas.end()) {
                        int x = std::max(0, (int)obj_meta->rect_params.left); int y = std::max(0, (int)obj_meta->rect_params.top);
                        int w = std::min((int)obj_meta->rect_params.width, img_width - x); int h = std::min((int)obj_meta->rect_params.height, img_height - y);

                        if (w > 0 && h > 0 && frame_bgr_data != NULL) {
                            std::string path_crop = "/workspace/techint_epp/events/CAMARA_" + std::to_string(camara_id) + "_PERSONA_ID_" + std::to_string(object_id) + "_f" + std::to_string(frame_meta->frame_num) + ".jpg";
                            
                            guardar_jpeg_plano(path_crop, frame_bgr_data, img_width, img_height, pitch, x, y, w, h);
                            std::cout << "[TEST GUARDADO] ¡Persona detectada y guardada en: " << path_crop << std::endl;
                            
                            lista_infracciones_guardadas.push_back(hash_unicidad);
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
