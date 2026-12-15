#ifndef ANALITICA_COLUMNA_HPP
#define ANALITICA_COLUMNA_HPP

#include <vector>
#include <cstdint>
#include <cmath>

struct PuntoROI { int x; int y; };

struct FondoColumna {
    bool inicializado = false;
    std::vector<uint8_t> pixeles_referencia;
};

static FondoColumna control_fondo_cam0;
static FondoColumna control_fondo_cam1;
static const std::vector<PuntoROI> ROI_CAM0 = {{1120,465}, {1240,380}, {1450,485}, {1330,580}};
static const std::vector<PuntoROI> ROI_CAM1 = {{465,475},  {675,400},  {775,480},  {555,580}};

static bool punto_en_poligono(int x, int y, const std::vector<PuntoROI>& poligono) {
    bool dentro = false;
    int n = poligono.size();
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
    for (const auto& p : poligono) {
        if (p.x < min_x) min_x = p.x;
        if (p.y < min_y) min_y = p.y;
        if (p.x > max_x) max_x = p.x;
        if (p.y > max_y) max_y = p.y;
    }
}

static double calcular_cambio_base_columna(int camara_id, uint8_t* frame_bgr_data, int pitch, int rx_min, int ry_min, int rx_max, int ry_max) {
    const std::vector<PuntoROI>& roi_actual = (camara_id == 0) ? ROI_CAM0 : ROI_CAM1;
    FondoColumna& fondo_actual = (camara_id == 0) ? control_fondo_cam0 : control_fondo_cam1;

    if (!fondo_actual.inicializado) {
        for (int y = ry_min; y <= ry_max; y += 4) {
            for (int x = rx_min; x <= rx_max; x += 4) {
                if (punto_en_poligono(x, y, roi_actual)) {
                    uint8_t* pixel = frame_bgr_data + (y * pitch) + (x * 3);
                    fondo_actual.pixeles_referencia.push_back(pixel[0]);
                    fondo_actual.pixeles_referencia.push_back(pixel[1]);
                    fondo_actual.pixeles_referencia.push_back(pixel[2]);
                }
            }
        }
        fondo_actual.inicializado = true;
        return 0.0;
    }

    size_t idx = 0;
    uint64_t suma_diferencias = 0;
    uint64_t total_pixeles_poligono = 0;

    for (int y = ry_min; y <= ry_max; y += 4) {
        for (int x = rx_min; x <= rx_max; x += 4) {
            if (punto_en_poligono(x, y, roi_actual)) {
                if (idx + 2 < fondo_actual.pixeles_referencia.size()) {
                    uint8_t* pixel = frame_bgr_data + (y * pitch) + (x * 3);
                    
                    suma_diferencias += std::abs((int)pixel[0] - (int)fondo_actual.pixeles_referencia[idx + 0]);
                    suma_diferencias += std::abs((int)pixel[1] - (int)fondo_actual.pixeles_referencia[idx + 1]);
                    suma_diferencias += std::abs((int)pixel[2] - (int)fondo_actual.pixeles_referencia[idx + 2]);
                    
                    total_pixeles_poligono++;
                    idx += 3;
                }
            }
        }
    }
    return (total_pixeles_poligono > 0) ? ((double)suma_diferencias / (total_pixeles_poligono * 3)) : 0.0;
}

#endif // ANALITICA_COLUMNA_HPP
