#ifndef PROBES_HPP
#define PROBES_HPP

#include <gst/gst.h>
#include <glib.h>
#include <iostream>
#include <algorithm>
#include "gstnvdsmeta.h"
#include "guardar_jpeg.hpp"
#include "cooldown_manager.hpp"

#define PRIMARY_GIE_PERSONAS_ID 1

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
                    
                    if (manager_cooldown.verificar_y_actualizar(camara_id, object_id)) {
                        
                        int x = std::max(0, (int)obj_meta->rect_params.left); int y = std::max(0, (int)obj_meta->rect_params.top);
                        int w = std::min((int)obj_meta->rect_params.width, img_width - x); int h = std::min((int)obj_meta->rect_params.height, img_height - y);

                        if (w > 0 && h > 0 && frame_bgr_data != NULL) {
                            std::string ts_string = manager_cooldown.obtener_timestamp_string();
                            std::string path_crop = "/workspace/techint_epp/events/CAMARA_" + std::to_string(camara_id) + 
                                                    "_ID_" + std::to_string(object_id) + "_" + ts_string + ".jpg";
                            
                            guardar_jpeg_plano(path_crop, frame_bgr_data, img_width, img_height, pitch, x, y, w, h);
                            std::cout << "\n>>> [FOTO DISPARADA] Nueva captura unica generada: " << path_crop << "\n" << std::endl;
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
