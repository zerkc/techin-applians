#ifndef ANALITICA_COLUMNA_HPP
#define ANALITICA_COLUMNA_HPP

#include <vector>
#include <cstdint>
#include <cmath>
#include <algorithm>
#include <unistd.h>
#include <iostream>

struct PuntoROI { int x; int y; };

struct FondoColumna {
    bool inicializado = false;
    int contador_warmup = 0; 
    std::vector<uint8_t> pixeles_referencia;
};

static FondoColumna control_fondo_cam0;
static FondoColumna control_fondo_cam1;

static std::vector<PuntoROI> ROI_CAM0;
static std::vector<PuntoROI> ROI_CAM1;

static void inicializar_coordenadas_por_hostname() {
    char hostname[1024];
    hostname[0] = '\0';
    gethostname(hostname, 1023);
    std::string name(hostname);

    if (name.find("jetson01") != std::string::npos) {
        std::cout << "🏭 [IA HOST CONFIG] Detectada JETSON 01 -> Cargando moldes SUDOESTE (555) y SUDESTE (556)" << std::endl;
        ROI_CAM0 = {{1120, 465}, {1240, 380}, {1450, 485}, {1330, 580}}; // Cam 555
        ROI_CAM1 = {{465, 475}, {675, 400}, {775, 480}, {555, 580}};     // Cam 556
    } else {
        std::cout << "🏭 [IA HOST CONFIG] Detectada JETSON 02 -> Cargando moldes NORESTE (557) y NOROESTE (558)" << std::endl;
        ROI_CAM0 = {{150, 580}, {330, 470}, {460, 535}, {260, 660}};   // Cam 557
        ROI_CAM1 =  {{1450, 250}, {1550, 185}, {1750, 245}, {1660, 335}}; // Cam 558
        

    }
}

static bool punto_en_poligono(int x, int y, const std::vector<PuntoROI>& poligono) {
    if (poligono.empty()) return false;
    bool dentro = false; int n = poligono.size();
    for (int i = 0, j = n - 1; i < n; j = i++) {
        if (((poligono[i].y > y) != (poligono[j].y > y)) &&
            (x < (poligono[j].x - poligono[i].x) * (y - poligono[i].y) / (poligono[j].y - poligono[i].y) + poligono[i].x)) {
            dentro = !dentro;
        }
    }
    return dentro;
}

static void obtener_limites_roi(const std::vector<PuntoROI>& poligono, int& min_x, int& min_y, int& max_x, int& max_y) {
    min_x = 1920; min_y = 1080; max_x = 0; max_y = 0;
    if (poligono.empty()) return;
    for (const auto& p : poligono) {
        if (p.x < min_x) min_x = p.x; if (p.y < min_y) min_y = p.y;
        if (p.x > max_x) max_x = p.x; if (p.y > max_y) max_y = p.y;
    }
}

static double calcular_cambio_base_columna(int camara_id, uint8_t* frame_bgr_data, int pitch, int rx_min, int ry_min, int rx_max, int ry_max) {
    const std::vector<PuntoROI>& roi_actual = (camara_id == 0) ? ROI_CAM0 : ROI_CAM1;
    FondoColumna& fondo_actual = (camara_id == 0) ? control_fondo_cam0 : control_fondo_cam1;

    if (roi_actual.empty()) return 0.0;

    // INICIALIZACIÓN INMEDIATA FLUIDA: Descartamos los primeros 30 frames continuos al arranque en milisegundos
    if (!fondo_actual.inicializado) {
        if (fondo_actual.contador_warmup < 30) {
            fondo_actual.contador_warmup++;
            return 0.0; 
        }
        
        std::cout << "🧱 [HARDWARE SYNC] Búfer estabilizado para Cam " << camara_id << " -> Capturando fondo de oro limpio." << std::endl;
        for (int y = ry_min; y <= ry_max; y += 4) {
            for (int x = rx_min; x <= rx_max; x += 4) {
                if (punto_en_poligono(x, y, roi_actual)) {
                    uint8_t* pixel = frame_bgr_data + (y * pitch) + (x * 3);
                    uint8_t gris = (uint8_t)(((int)pixel[0] + (int)pixel[1] + (int)pixel[2]) / 3);
                    fondo_actual.pixeles_referencia.push_back(gris);
                }
            }
        }
        fondo_actual.inicializado = true; return 0.0;
    }

    size_t idx = 0; uint64_t suma_diferencias = 0; uint64_t total_pixeles_poligono = 0;

    for (int y = ry_min; y <= ry_max; y += 4) {
        for (int x = rx_min; x <= rx_max; x += 4) {
            if (punto_en_poligono(x, y, roi_actual)) {
                if (idx < fondo_actual.pixeles_referencia.size()) {
                    uint8_t* pixel = frame_bgr_data + (y * pitch) + (x * 3);
                    uint8_t gris_actual = (uint8_t)(((int)pixel[0] + (int)pixel[1] + (int)pixel[2]) / 3);
                    uint8_t gris_fondo = fondo_actual.pixeles_referencia[idx];

                    suma_diferencias += std::abs((int)gris_actual - (int)gris_fondo);
                    total_pixeles_poligono++; idx++;
                }
            }
        }
    }
    return (total_pixeles_poligono > 0) ? ((double)suma_diferencias / total_pixeles_poligono) : 0.0;
}
#endif // ANALITICA_COLUMNA_HPP
