#ifndef ANALYTICS_STRUCTS_HPP
#define ANALYTICS_STRUCTS_HPP

#include <gst/gst.h>
#include "gstnvdsmeta.h"
#include "nvds_analytics_meta.h"

struct EstadosROI {
    bool obstruido_cam0 = false;
    bool obstruido_cam1 = false;
};

static inline EstadosROI procesar_metadatos_roi(NvDsFrameMeta *frame_meta, int camara_id) {
    EstadosROI estados;
    for (NvDsUserMetaList *l_user = frame_meta->frame_user_meta_list; l_user != NULL; l_user = l_user->next) {
        NvDsUserMeta *user_meta = (NvDsUserMeta *)l_user->data;
        if (user_meta->base_meta.meta_type == NVDS_USER_FRAME_META_ANALYTICS) {
            NvDsAnalyticsFrameMeta *analytics_meta = (NvDsAnalyticsFrameMeta *)user_meta->user_meta_data;
            if (analytics_meta->objInROIStatus.find("roi-columna") != analytics_meta->objInROIStatus.end()) {
                int estado_roi = analytics_meta->objInROIStatus["roi-columna"];
                if (camara_id == 0 && estado_roi == 1) estados.obstruido_cam0 = true;
                if (camara_id == 1 && estado_roi == 1) estados.obstruido_cam1 = true;
            }
        }
    }
    return estados;
}

#endif // ANALYTICS_STRUCTS_HPP
