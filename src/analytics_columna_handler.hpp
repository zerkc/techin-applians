#ifndef ANALYTICS_COLUMNA_HANDLER_HPP
#define ANALYTICS_COLUMNA_HANDLER_HPP

#include <gst/gst.h>
#include "gstnvdsmeta.h"
#include "nvds_analytics_meta.h"

// Extrae el estado real del ROI de hardware de NVIDIA (true = Obstruido, false = Limpio)
static inline void extraer_estado_roi_nativo(NvDsBatchMeta *batch_meta, bool &roi_555, bool &roi_556) {
    roi_555 = false;
    roi_556 = false;

    for (NvDsFrameMetaList *l_frame = batch_meta->frame_meta_list; l_frame != NULL; l_frame = l_frame->next) {
        NvDsFrameMeta *frame_meta = (NvDsFrameMeta *) l_frame->data;
        if (!frame_meta) continue;

        // Masticamos los metadatos adjuntos al frame de la grúa por nvdsanalytics
        for (NvDsUserMetaList *l_user = frame_meta->frame_user_meta_list; l_user != NULL; l_user = l_user->next) {
            NvDsUserMeta *user_meta = (NvDsUserMeta *)l_user->data;
            // >>> REPARACIÓN DE SINTAXIS NATIVA DE NVIDIA: NVDS_USER_FRAME_META_NVDSANALYTICS <<<
            if (user_meta->base_meta.meta_type == NVDS_USER_FRAME_META_NVDSANALYTICS) {
                NvDsAnalyticsFrameMeta *analytics_meta = (NvDsAnalyticsFrameMeta *)user_meta->user_meta_data;
                
                // Evaluamos si el polígono oficial "roi-columna" registra presencia de objetos (> 0)
                if (analytics_meta->objInROIcnt.find("roi-columna") != analytics_meta->objInROIcnt.end()) {
                    uint32_t conteo_objetos = analytics_meta->objInROIcnt["roi-columna"];
                    if (conteo_objetos > 0) {
                        if (frame_meta->source_id == 0) roi_555 = true;
                        if (frame_meta->source_id == 1) roi_556 = true;
                    }
                }
            }
        }
    }
}

#endif // ANALYTICS_COLUMNA_HANDLER_HPP
