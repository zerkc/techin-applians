#include <iostream>
#include <vector>
#include <cmath>
#include "nvdsinfer_custom_impl.h"

extern "C" bool NvDsInferParseCustomYoloV8_80Clases(
    std::vector<NvDsInferLayerInfo> const &outputLayersInfo,
    NvDsInferNetworkInfo const &networkInfo,
    NvDsInferParseDetectionParams const &detectionParams,
    std::vector<NvDsInferObjectDetectionInfo> &objectList);

static NvDsInferObjectDetectionInfo convertBBox(float const &bx, float const &by, float const &bw, float const &bh, 
                                                NvDsInferNetworkInfo const &networkInfo) {
    NvDsInferObjectDetectionInfo b;
    float x1 = bx - bw / 2.0f;
    float y1 = by - bh / 2.0f;
    b.left = (x1 < 0.0f) ? 0.0f : (x1 > networkInfo.width - 1.0f) ? networkInfo.width - 1.0f : x1;
    b.top = (y1 < 0.0f) ? 0.0f : (y1 > networkInfo.height - 1.0f) ? networkInfo.height - 1.0f : y1;
    b.width = (bw < 0.0f) ? 0.0f : (x1 + bw > networkInfo.width - 1.0f) ? networkInfo.width - 1.0f - x1 : bw;
    b.height = (bh < 0.0f) ? 0.0f : (y1 + bh > networkInfo.height - 1.0f) ? networkInfo.height - 1.0f - y1 : bh;
    return b;
}

extern "C" bool NvDsInferParseCustomYoloV8_80Clases(
    std::vector<NvDsInferLayerInfo> const &outputLayersInfo,
    NvDsInferNetworkInfo const &networkInfo,
    NvDsInferParseDetectionParams const &detectionParams,
    std::vector<NvDsInferObjectDetectionInfo> &objectList) {

    if (outputLayersInfo.empty()) {
        std::cerr << "❌ [PARSER CUSTOM] Error: No se recibieron capas de salida desde TensorRT." << std::endl;
        return false;
    }

    const NvDsInferLayerInfo &layer = outputLayersInfo[0];
    float *output = (float *)layer.buffer;

    unsigned int num_classes = 80; 
    unsigned int num_anchors = (layer.inferDims.numDims == 2) ? layer.inferDims.d[1] : 8400; 

    for (unsigned int i = 0; i < num_anchors; ++i) {
        float max_prob = 0.0f;
        int class_id = -1;

        // >>> SINTONÍA DE SILICIO: Corregido el iterador c < num_classes de forma estricta <<<
        for (unsigned int c = 0; c < num_classes; ++c) {
            float prob = output[(4 + c) * num_anchors + i];
            if (prob > max_prob) {
                max_prob = prob;
                class_id = c;
            }
        }

        if (class_id >= 0 && max_prob >= detectionParams.perClassThreshold[class_id]) {
            float bx = output[0 * num_anchors + i];
            float by = output[1 * num_anchors + i];
            float bw = output[2 * num_anchors + i];
            float bh = output[3 * num_anchors + i];

            NvDsInferObjectDetectionInfo res = convertBBox(bx, by, bw, bh, networkInfo);
            res.classId = class_id;
            res.detectionConfidence = max_prob;

            objectList.push_back(res);
        }
    }
    return true;
}
