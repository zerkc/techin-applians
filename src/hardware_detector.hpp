#ifndef HARDWARE_DETECTOR_HPP
#define HARDWARE_DETECTOR_HPP

#include <iostream>
#include <string>
#include <unistd.h>

struct InfoEquipo {
    bool es_jetson01;
    int cam_id_0;
    int cam_id_1;
    std::string log_tag0;
    std::string log_tag1;
};

static inline InfoEquipo detectar_hardware_y_camaras() {
    char host[256] = {0};
    gethostname(host, 255);
    std::string name(host);
    
    InfoEquipo info;
    info.es_jetson01 = (name.find("jetson01") != std::string::npos);
    info.cam_id_0 = info.es_jetson01 ? 555 : 557;
    info.cam_id_1 = info.es_jetson01 ? 556 : 558;
    info.log_tag0 = info.es_jetson01 ? "SUDOESTE (555)" : "NORESTE (557)";
    info.log_tag1 = info.es_jetson01 ? "SUDESTE (556)" : "NOROESTE (558)";

    static bool cartel_impreso = false;
    if (!cartel_impreso) {
        std::cout << "\n==================================================================" << std::endl;
        if (info.es_jetson01) {
            std::cout << " 🖥️  [IDENTIFICACIÓN DE HARDWARE]: >> EJECUTANDO EN JETSON 01 <<" << std::endl;
            std::cout << " 📡 CAPTURANDO FLUJOS DE GRÚAS: " << info.log_tag0 << " Y " << info.log_tag1 << std::endl;
        } else {
            std::cout << " 🖥️  [IDENTIFICACIÓN DE HARDWARE]: >> EJECUTANDO EN JETSON 02 <<" << std::endl;
            std::cout << " 📡 CAPTURANDO FLUJOS DE GRÚAS: " << info.log_tag0 << " Y " << info.log_tag1 << std::endl;
        }
        std::cout << "==================================================================\n" << std::endl;
        cartel_impreso = true;
    }
    return info;
}

#endif // HARDWARE_DETECTOR_HPP
