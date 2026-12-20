#ifndef ANALITICA_COLUMNA_HPP
#define ANALITICA_COLUMNA_HPP

#include <vector>
#include <cstdint>
#include <cmath>
#include <algorithm>

struct PuntoROI { int x; int y; };

// Person box in frame coordinates (inclusive corners). Blocks near it are masked out of the evaluation.
struct RectPersona { int x0, y0, x1, y1; };

// Result of one column evaluation.
struct ResultadoColumna {
    double score;    // fraction of evaluated blocks flagged as changed, in [0, 1]
    bool obstruida;  // temporal state after the persistence rules
    bool indeterminada;  // true when too much of the ROI was masked by person boxes; state unchanged

    // Explicit constructor: the app builds with -std=c++11, where a default member initializer
    // would make this struct a non-aggregate and break brace initialization such as {0.0, false}.
    ResultadoColumna(double s = 0.0, bool o = false, bool i = false) : score(s), obstruida(o), indeterminada(i) {}
};

// ---- Tunables ---------------------------------------------------------------
static constexpr int    PASO_MUESTREO         = 4;     // sample grid step in px (unchanged grid)
static constexpr int    MUESTRAS_BLOQUE       = 8;     // 8x8 samples per block = 32 px
static constexpr int    MIN_MUESTRAS_BLOQUE   = 16;    // valid samples required to evaluate a block
static constexpr double NCC_MINIMO            = 0.6;   // NCC below this => block changed
static constexpr double DESV_FONDO_PLANO      = 4.0;   // reference std below this => flat floor
static constexpr double DESV_OBJETO_PLANO     = 12.0;  // flat floor: current std above this => changed
static constexpr double FRACCION_CANDIDATA    = 0.15;  // changed blocks / evaluated blocks
static constexpr int    MUESTRAS_PARA_OBSTRUIR = 3;    // consecutive candidates to set obstruida
static constexpr int    MUESTRAS_PARA_LIBERAR  = 2;    // consecutive clean samples to clear it
static constexpr double ALPHA_FONDO          = 0.02;  // slow EMA, applied to clean blocks only (not when fixed)
static constexpr int    MARGEN_PERSONA        = 16;    // px added around each person box before masking
static constexpr double FRACCION_ENMASCARADA_MAX = 0.6; // masked share above this => sample is indeterminate

// ---- Per-camera state -------------------------------------------------------
struct FondoColumna {
    bool inicializado = false;
    std::vector<uint8_t> valido;        // 1 if the grid sample lies inside the ROI polygon
    std::vector<float> referencia;      // reference gray level per grid sample
    int candidatas_consecutivas = 0;
    int limpias_consecutivas = 0;
    bool obstruida = false;
    bool fijo = false;                  // fixed empty-column reference: never updated, never re-learned
};

static FondoColumna control_fondo_cam0;
static FondoColumna control_fondo_cam1;

// >>> COORDENADAS ORIGINALES CERTIFICADAS DE LA JETSON 01 <<<
static const std::vector<PuntoROI> ROI_CAM0 = {{1120, 465}, {1240, 380}, {1450, 485}, {1330, 580}}; // Cam 555 (SUDOESTE)
static const std::vector<PuntoROI> ROI_CAM1 = {{465, 475}, {675, 400}, {775, 480}, {555, 580}};     // Cam 556 (SUDESTE)

static bool punto_en_poligono(int x, int y, const std::vector<PuntoROI>& poligono) {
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
    for (const auto& p : poligono) {
        if (p.x < min_x) min_x = p.x; if (p.y < min_y) min_y = p.y;
        if (p.x > max_x) max_x = p.x; if (p.y > max_y) max_y = p.y;
    }
}

// Forget the reference, persistence state and fixed flag of one camera (next call re-learns the first frame).
static void reiniciar_fondo_columna(int camara_id) {
    FondoColumna& fondo = (camara_id == 0) ? control_fondo_cam0 : control_fondo_cam1;
    fondo = FondoColumna();
}

// Gray level from a BGR pixel (BT.601 luma weights, integer-equivalent precision is enough here).
static float gris_bgr(const uint8_t* p) {
    return 0.114f * p[0] + 0.587f * p[1] + 0.299f * p[2];
}

// Block change test. `m` holds the flat grid indices of the valid samples of one block.
static bool bloque_cambiado(const std::vector<size_t>& m, const std::vector<float>& actual, const std::vector<float>& referencia) {
    const double n = (double)m.size();
    double media_ref = 0.0, media_act = 0.0;
    for (size_t k : m) { media_ref += referencia[k]; media_act += actual[k]; }
    media_ref /= n; media_act /= n;

    double var_ref = 0.0, var_act = 0.0, cov = 0.0;
    for (size_t k : m) {
        double dr = referencia[k] - media_ref;
        double da = actual[k] - media_act;
        var_ref += dr * dr; var_act += da * da; cov += dr * da;
    }
    double desv_ref = std::sqrt(var_ref / n);
    double desv_act = std::sqrt(var_act / n);

    // Flat reference (e.g. bare floor): NCC is undefined, so use the current texture energy instead.
    if (desv_ref < DESV_FONDO_PLANO) return desv_act > DESV_OBJETO_PLANO;

    double ncc = (var_act > 0.0) ? cov / std::sqrt(var_ref * var_act) : 0.0;
    return ncc < NCC_MINIMO;
}

// Samples the step-4 grid over the ROI bbox: gray level of each sample that lies inside the polygon.
static void muestrear_rejilla(const std::vector<PuntoROI>& roi, const uint8_t* frame_bgr_data, int pitch,
                              int rx_min, int ry_min, int cols, int filas,
                              std::vector<uint8_t>& valido, std::vector<float>& actual) {
    for (int j = 0; j < filas; ++j) {
        int y = ry_min + j * PASO_MUESTREO;
        for (int i = 0; i < cols; ++i) {
            int x = rx_min + i * PASO_MUESTREO;
            if (!punto_en_poligono(x, y, roi)) continue;
            size_t k = (size_t)j * cols + i;
            valido[k] = 1;
            actual[k] = gris_bgr(frame_bgr_data + (size_t)y * pitch + (size_t)x * 3);
        }
    }
}

// True if the block's frame rect [xa..xb] x [ya..yb] touches any person box grown by MARGEN_PERSONA.
static bool bloque_enmascarado(int xa, int xb, int ya, int yb, const std::vector<RectPersona>& personas) {
    for (const RectPersona& p : personas) {
        if (xa <= p.x1 + MARGEN_PERSONA && xb >= p.x0 - MARGEN_PERSONA &&
            ya <= p.y1 + MARGEN_PERSONA && yb >= p.y0 - MARGEN_PERSONA) return true;
    }
    return false;
}

// Fixed empty-column reference: captures the gray grid from this frame and keeps it frozen.
// `roi` (optional): column polygon from the analytics config; nullptr keeps the built-in ROI_CAM0/1.
static void fijar_referencia_columna(int camara_id, uint8_t* frame_bgr_data, int pitch, int rx_min, int ry_min, int rx_max, int ry_max,
                                     const std::vector<PuntoROI>* roi = nullptr) {
    const std::vector<PuntoROI>& roi_actual = roi ? *roi : ((camara_id == 0) ? ROI_CAM0 : ROI_CAM1);
    FondoColumna& fondo = (camara_id == 0) ? control_fondo_cam0 : control_fondo_cam1;

    const int cols  = (rx_max - rx_min) / PASO_MUESTREO + 1;
    const int filas = (ry_max - ry_min) / PASO_MUESTREO + 1;
    const size_t n = (size_t)cols * (size_t)filas;

    std::vector<uint8_t> valido(n, 0);
    std::vector<float> actual(n, 0.0f);
    muestrear_rejilla(roi_actual, frame_bgr_data, pitch, rx_min, ry_min, cols, filas, valido, actual);

    fondo = FondoColumna();
    fondo.inicializado = true;
    fondo.valido = valido;
    fondo.referencia = actual;
    fondo.fijo = true;
}

// `personas` (optional): person boxes in frame coordinates; nullptr keeps the unmasked behaviour.
// `roi` (optional): column polygon from the analytics config; nullptr keeps the built-in ROI_CAM0/1.
// The bbox (rx_min..ry_max) is the caller's job and must enclose the polygon in use.
static ResultadoColumna calcular_cambio_base_columna(int camara_id, uint8_t* frame_bgr_data, int pitch, int rx_min, int ry_min, int rx_max, int ry_max,
                                                     const std::vector<RectPersona>* personas = nullptr,
                                                     const std::vector<PuntoROI>* roi = nullptr) {
    const std::vector<PuntoROI>& roi_actual = roi ? *roi : ((camara_id == 0) ? ROI_CAM0 : ROI_CAM1);
    FondoColumna& fondo = (camara_id == 0) ? control_fondo_cam0 : control_fondo_cam1;

    // Sample grid: same positions as the original step-4 scan over the ROI bbox.
    const int cols  = (rx_max - rx_min) / PASO_MUESTREO + 1;
    const int filas = (ry_max - ry_min) / PASO_MUESTREO + 1;
    const size_t n = (size_t)cols * (size_t)filas;

    std::vector<uint8_t> valido(n, 0);
    std::vector<float> actual(n, 0.0f);
    muestrear_rejilla(roi_actual, frame_bgr_data, pitch, rx_min, ry_min, cols, filas, valido, actual);

    // Fixed reference is never re-learned: a grid mismatch is ignored (score 0, state kept).
    if (fondo.fijo && fondo.valido.size() != n) return {0.0, fondo.obstruida, false};

    // First call (or grid size change): the current frame becomes the reference.
    if (!fondo.inicializado || fondo.valido.size() != n) {
        fondo = FondoColumna();
        fondo.inicializado = true;
        fondo.valido = valido;
        fondo.referencia = actual;
        return {0.0, false};
    }

    const int bloques_x = (cols + MUESTRAS_BLOQUE - 1) / MUESTRAS_BLOQUE;
    const int bloques_y = (filas + MUESTRAS_BLOQUE - 1) / MUESTRAS_BLOQUE;
    int considerados = 0, enmascarados = 0, evaluados = 0, cambiados = 0;
    std::vector<size_t> miembros;
    miembros.reserve(MUESTRAS_BLOQUE * MUESTRAS_BLOQUE);

    for (int by = 0; by < bloques_y; ++by) {
        for (int bx = 0; bx < bloques_x; ++bx) {
            miembros.clear();
            int j1 = std::min(filas, (by + 1) * MUESTRAS_BLOQUE);
            int i1 = std::min(cols,  (bx + 1) * MUESTRAS_BLOQUE);
            for (int j = by * MUESTRAS_BLOQUE; j < j1; ++j) {
                for (int i = bx * MUESTRAS_BLOQUE; i < i1; ++i) {
                    size_t k = (size_t)j * cols + i;
                    if (valido[k]) miembros.push_back(k);
                }
            }
            if ((int)miembros.size() < MIN_MUESTRAS_BLOQUE) continue;
            ++considerados;

            if (personas && bloque_enmascarado(rx_min + bx * MUESTRAS_BLOQUE * PASO_MUESTREO, rx_min + (i1 - 1) * PASO_MUESTREO,
                                               ry_min + by * MUESTRAS_BLOQUE * PASO_MUESTREO, ry_min + (j1 - 1) * PASO_MUESTREO,
                                               *personas)) {
                ++enmascarados;   // person-covered block: out of numerator and denominator, no reference update
                continue;
            }

            ++evaluados;
            if (bloque_cambiado(miembros, actual, fondo.referencia)) {
                ++cambiados;   // reference frozen on changed blocks so objects are not absorbed
                continue;
            }
            if (!fondo.fijo) {  // fixed reference: never updated
                for (size_t k : miembros) {  // slow update on clean blocks only
                    fondo.referencia[k] = (float)((1.0 - ALPHA_FONDO) * fondo.referencia[k] + ALPHA_FONDO * actual[k]);
                }
            }
        }
    }

    const double fraccion = (evaluados > 0) ? (double)cambiados / evaluados : 0.0;

    // Too much of the ROI hidden by person boxes: no usable evidence, persistence state left unchanged.
    if (considerados > 0 && (double)enmascarados > FRACCION_ENMASCARADA_MAX * considerados) {
        return {fraccion, fondo.obstruida, true};
    }

    // Temporal persistence: N consecutive candidates to obstruct, M consecutive clean samples to clear.
    if (fraccion >= FRACCION_CANDIDATA) {
        fondo.candidatas_consecutivas++;
        fondo.limpias_consecutivas = 0;
        if (fondo.candidatas_consecutivas >= MUESTRAS_PARA_OBSTRUIR) fondo.obstruida = true;
    } else {
        fondo.limpias_consecutivas++;
        fondo.candidatas_consecutivas = 0;
        if (fondo.limpias_consecutivas >= MUESTRAS_PARA_LIBERAR) fondo.obstruida = false;
    }

    return {fraccion, fondo.obstruida};
}
#endif // ANALITICA_COLUMNA_HPP
