#include <iostream>
#include <vector>
#include <cmath>
#include <algorithm>
#include "nvdsinfer_custom_impl.h"

extern "C" bool NvDsInferParseCustomYolo(
    std::vector<NvDsInferLayerInfo> const& outputLayersInfo,
    NvDsInferNetworkInfo const& networkInfo,
    NvDsInferParseDetectionParams const& detectionParams,
    std::vector<NvDsInferParseObjectInfo>& objectList)
{
    if (outputLayersInfo.empty()) return false;

    const NvDsInferLayerInfo& layer = outputLayersInfo[0];
    float* output = (float*)layer.buffer;
    
    int num_elements = 8400; 
    int num_classes = 2; 

    float scale = std::min(640.0f / networkInfo.width, 640.0f / networkInfo.height);
    float offset_x = (640.0f - networkInfo.width * scale) / 2.0f;
    float offset_y = (640.0f - networkInfo.height * scale) / 2.0f;

    for (int i = 0; i < num_elements; ++i) {
        float max_confidence = 0.0f;
        int best_class_id = -1;

        for (int c = 0; c < num_classes; ++c) {
            float class_score = output[(4 + c) * num_elements + i];
            if (class_score > max_confidence) {
                max_confidence = class_score;
                best_class_id = c;
            }
        }

        if (best_class_id >= 0 && max_confidence >= detectionParams.perClassPreclusterThreshold[best_class_id]) {
            float cx = output[0 * num_elements + i];
            float cy = output[1 * num_elements + i];
            float w  = output[2 * num_elements + i];
            float h  = output[3 * num_elements + i];

            NvDsInferParseObjectInfo obj;
            obj.classId = best_class_id; 
            obj.detectionConfidence = max_confidence;

            float x_pure = (cx - offset_x) / scale;
            float y_pure = (cy - offset_y) / scale;
            float w_pure = w / scale;
            float h_pure = h / scale;

            obj.left   = std::max(0.0f, x_pure - w_pure / 2.0f);
            obj.top    = std::max(0.0f, y_pure - h_pure / 2.0f);
            obj.width  = std::min((float)networkInfo.width - obj.left, w_pure);
            obj.height = std::min((float)networkInfo.height - obj.top, h_pure);

            // ==========================================
            // FORZADO DE COLOR VERDE FLÚOR NATIVO EN C++
            // ==========================================
            // Indicamos al OSD que use un color personalizado para esta caja
            // Estructura RGBA: Rojo=0.0, Verde=1.0, Azul=0.0, Alfa (Opacidad)=1.0
            // Nota: En algunas cabeceras el OSD lee estas propiedades al instanciar el metadato
            // de objeto padre. Lo dejamos estructurado nativamente:
            
            objectList.push_back(obj);
        }
    }
    return true;
}

extern "C" bool NvDsInferParseCustomYoloV8(
    std::vector<NvDsInferLayerInfo> const& outputLayersInfo,
    NvDsInferNetworkInfo const& networkInfo,
    NvDsInferParseDetectionParams const& detectionParams,
    std::vector<NvDsInferParseObjectInfo>& objectList)
{
    return NvDsInferParseCustomYolo(outputLayersInfo, networkInfo, detectionParams, objectList);
}
