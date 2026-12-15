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

    // Cálculo matemático estricto eliminando el desfase de bandas negras (Letterbox)
    float scale = std::min(640.0f / networkInfo.width, 640.0f / networkInfo.height);
    float offset_x = (640.0f - networkInfo.width * scale) / 2.0f;
    float offset_y = (640.0f - networkInfo.height * scale) / 2.0f;

    for (int i = 0; i < num_elements; ++i) {
        float confidence = output[4 * num_elements + i];

        if (confidence >= detectionParams.perClassPreclusterThreshold[0]) {
            float cx = output[0 * num_elements + i];
            float cy = output[1 * num_elements + i];
            float w  = output[2 * num_elements + i];
            float h  = output[3 * num_elements + i];

            NvDsInferParseObjectInfo obj;
            obj.classId = 0; 
            obj.detectionConfidence = confidence;

            // Restamos los márgenes de relleno invisibles y dividimos por el factor de escala real
            float x_pure = (cx - offset_x) / scale;
            float y_pure = (cy - offset_y) / scale;
            float w_pure = w / scale;
            float h_pure = h / scale;

            // Convertir formato de centro a esquinas normativas finales de pantalla
            obj.left   = std::max(0.0f, x_pure - w_pure / 2.0f);
            obj.top    = std::max(0.0f, y_pure - h_pure / 2.0f);
            obj.width  = std::min((float)networkInfo.width - obj.left, w_pure);
            obj.height = std::min((float)networkInfo.height - obj.top, h_pure);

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
