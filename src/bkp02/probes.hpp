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
#define SECONDARY_GIE_CASCOS_ID 2
#define CLASS_ID_SIN_CASCO 1

static std::vector<uint64_t> lista_infracciones_guardadas;

static void aplicar_color_alerta(NvDsObjectMeta *obj_meta, bool infraccion) {
    if (infraccion) {
        obj_meta->rect_params.border_color.red = 1.0; obj_meta->rect_params.border_color.green = 0.0; obj_meta->rect_params.border_color.blue = 0.0; obj_meta->rect_params.border_color.alpha = 1.0;
        obj_meta->rect_params.has_bg_color = 1; obj_meta->rect_params.bg_color.red = 1.0; obj_meta->rect_params.bg_color.green = 0.0; obj_meta->rect_params.bg_color.blue = 0.0; obj_meta->rect_params.bg_color.alpha = 0.15;
    } else {
        obj_meta->rect_params.border_color.red = 0.0; obj_meta->rect_params.border_color.green = 0.0; obj_meta->rect_params.border_color.blue = 1.0; obj_meta->rect_params.border_color.alpha = 1.0;
        obj_meta->rect_params.has_bg_color = 0;
    }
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
            std::cout << "[PROBE] --- Frame: " << frame_meta->frame_num << " ---" << std::endl;

            for (NvDsObjectMetaList *l_obj = frame_meta->obj_meta_list; l_obj != NULL; l_obj = l_obj->next) {
                NvDsObjectMeta *obj_meta = (NvDsObjectMeta *) l_obj->data;

                if (obj_meta->unique_component_id == PRIMARY_GIE_PERSONAS_ID) {
                    bool sin_casco = false;
                    uint64_t object_id = obj_meta->object_id;
                    std::cout << "  -> [TRACKER] ID Persona: " << object_id << " | Conf: " << obj_meta->confidence << std::endl;

                    for (NvDsClassifierMetaList *l_class = obj_meta->classifier_meta_list; l_class != NULL; l_class = l_class->next) {
                        NvDsClassifierMeta *class_meta = (NvDsClassifierMeta *) l_class->data;
                        if (class_meta->unique_component_id == SECONDARY_GIE_CASCOS_ID) {
                            for (NvDsLabelInfoList *l_label = class_meta->label_info_list; l_label != NULL; l_label = l_label->next) {
                                NvDsLabelInfo *label_info = (NvDsLabelInfo *) l_label->data;
                                std::cout << "     |__ [SGIE] Clase: " << label_info->result_class_id << " (" << label_info->result_label << ")" << std::endl;
                                if (label_info->result_class_id == CLASS_ID_SIN_CASCO) sin_casco = true;
                            }
                        }
                    }

                    aplicar_color_alerta(obj_meta, sin_casco);

                    if (sin_casco) {
                        auto it = std::find(lista_infracciones_guardadas.begin(), lista_infracciones_guardadas.end(), object_id);
                        if (it == lista_infracciones_guardadas.end()) {
                            int x = std::max(0, (int)obj_meta->rect_params.left); int y = std::max(0, (int)obj_meta->rect_params.top);
                            int w = std::min((int)obj_meta->rect_params.width, img_width - x); int h = std::min((int)obj_meta->rect_params.height, img_height - y);

                            if (w > 0 && h > 0 && frame_bgr_data != NULL) {
                                std::string path_crop = "/workspace/techint_epp/events/INFRACCION_ID_" + std::to_string(object_id) + "_f" + std::to_string(frame_meta->frame_num) + ".jpg";
                                guardar_jpeg_plano(path_crop, frame_bgr_data, img_width, img_height, pitch, x, y, w, h);
                                std::cout << "     [ALERTA] FOTO GUARDADA en: " << path_crop << std::endl;
                                lista_infracciones_guardadas.push_back(object_id);
                            }
                        } else {
                            std::cout << "     [OMITIDO] ID: " << object_id << " ya fotografiado." << std::endl;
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
