#ifndef EPP_UTILS_HPP
#define EPP_UTILS_HPP

#include <string>
#include <vector>
#include <fstream>
#include "guardar_jpeg.hpp"
#include "base64.hpp"
#include "azure_iot_manager.hpp"

static void capturar_y_despachar(int cam, uint64_t id, int flag, int conf, uint8_t* data, int w, int h, int pitch, int cx, int cy, int cw, int ch, const std::string& pref) {
    if (cw <= 0 || ch <= 0 || data == NULL) return;
    
    std::string path = "/workspace/techint_epp/events/" + pref + "_" + std::to_string(cam) + "_ID_" + std::to_string(id) + "_" + std::to_string(time(NULL)) + ".jpg";
    guardar_jpeg_plano(path, data, w, h, pitch, cx, cy, cw, ch);
    
    std::ifstream f(path, std::ios::binary);
    if (f.is_open()) {
        std::vector<uint8_t> b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()); 
        f.close();
        std::string b64 = calcular_base64_puro(b);
        if (!b64.empty()) {
            AzureIoTManager::enviar_telemetria_directa(cam, id, flag, b64, conf);
        }
    }
}

#endif
