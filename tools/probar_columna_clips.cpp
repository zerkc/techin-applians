// Offline harness: feeds raw bgr24 1920x1080 frames (one frame per sample) through
// calcular_cambio_base_columna for camera 0 (ROI_CAM0) and prints CSV to stdout.
//
// Build:
//   g++ -std=c++17 -O2 tools/probar_columna_clips.cpp -o /tmp/probar_columna
// Run (one process per clip so detector state resets):
//   ffmpeg -v error -i <clip> -vf fps=1 -f rawvideo -pix_fmt bgr24 - | /tmp/probar_columna 1 <camara_id>
// Optional fixed reference (one raw bgr24 1920x1080 frame of the EMPTY column, learned once, never updated):
//   ffmpeg -v error -i <clip> -vf fps=1 -f rawvideo -pix_fmt bgr24 - | /tmp/probar_columna 1 <camara_id> <reference_raw_bgr_file>
// Optional per-block dump (needs a fixed reference; pass "-" as the reference to skip it):
//   ffmpeg ... | /tmp/probar_columna 1 <camara_id> <reference_raw_bgr_file|-> <dump_blocks_dir>
// Writes <dump_blocks_dir>/s<NNN>.tsv for the first 6 samples: one line per evaluated block with its
// frame rectangle (x0 y0 x1 y1, inclusive) and status ok | changed | skip (too few valid samples).
// Flags are recomputed with the header's own block functions (bloque_cambiado, muestrear_rejilla) and
// the same block grid; the fixed reference is not modified by the call, so the flags match the detector.
//
// <seconds_between_samples> only derives the t_seconds column; frames are not resampled here.
// <camara_id> is 0 (ROI_CAM0) or 1 (ROI_CAM1); it selects the ROI bbox, the detector camera
// state and its reset.
// Output: a header line, then one line per sample: t_seconds,score,obstruida

#include "../src/analitica_columna.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {
constexpr int    kAncho       = 1920;
constexpr int    kAlto        = 1080;
constexpr int    kPitch       = kAncho * 3;
constexpr size_t kBytesFrame  = (size_t)kPitch * (size_t)kAlto;
constexpr long   kMuestrasVolcado = 6;
}  // namespace

// Per-block flags for one sample, using the header's own block grid and NCC rule.
// Requires the camera reference to be fixed (its referencia is not touched by this function).
static bool volcar_bloques(const std::string& ruta, int camara_id, uint8_t* frame, int pitch,
                           int rx_min, int ry_min, int rx_max, int ry_max) {
    const std::vector<PuntoROI>& roi = (camara_id == 0) ? ROI_CAM0 : ROI_CAM1;
    const FondoColumna& fondo = (camara_id == 0) ? control_fondo_cam0 : control_fondo_cam1;
    const int cols  = (rx_max - rx_min) / PASO_MUESTREO + 1;
    const int filas = (ry_max - ry_min) / PASO_MUESTREO + 1;
    const size_t n = (size_t)cols * (size_t)filas;
    if (!fondo.fijo || fondo.referencia.size() != n) return false;

    std::vector<uint8_t> valido(n, 0);
    std::vector<float> actual(n, 0.0f);
    muestrear_rejilla(roi, frame, pitch, rx_min, ry_min, cols, filas, valido, actual);

    std::FILE* f = std::fopen(ruta.c_str(), "w");
    if (f == nullptr) return false;
    std::fprintf(f, "bx\tby\tx0\ty0\tx1\ty1\tstatus\n");

    const int bloques_x = (cols + MUESTRAS_BLOQUE - 1) / MUESTRAS_BLOQUE;
    const int bloques_y = (filas + MUESTRAS_BLOQUE - 1) / MUESTRAS_BLOQUE;
    std::vector<size_t> miembros;
    miembros.reserve(MUESTRAS_BLOQUE * MUESTRAS_BLOQUE);
    for (int by = 0; by < bloques_y; ++by) {
        for (int bx = 0; bx < bloques_x; ++bx) {
            miembros.clear();
            int j1 = std::min(filas, (by + 1) * MUESTRAS_BLOQUE);
            int i1 = std::min(cols,  (bx + 1) * MUESTRAS_BLOQUE);
            for (int j = by * MUESTRAS_BLOQUE; j < j1; ++j)
                for (int i = bx * MUESTRAS_BLOQUE; i < i1; ++i) {
                    size_t k = (size_t)j * cols + i;
                    if (valido[k]) miembros.push_back(k);
                }
            const int x0 = rx_min + bx * MUESTRAS_BLOQUE * PASO_MUESTREO;
            const int x1 = rx_min + (i1 - 1) * PASO_MUESTREO;
            const int y0 = ry_min + by * MUESTRAS_BLOQUE * PASO_MUESTREO;
            const int y1 = ry_min + (j1 - 1) * PASO_MUESTREO;
            const char* estado = "skip";
            if ((int)miembros.size() >= MIN_MUESTRAS_BLOQUE)
                estado = bloque_cambiado(miembros, actual, fondo.referencia) ? "changed" : "ok";
            std::fprintf(f, "%d\t%d\t%d\t%d\t%d\t%d\t%s\n", bx, by, x0, y0, x1, y1, estado);
        }
    }
    std::fclose(f);
    return true;
}

int main(int argc, char** argv) {
    if (argc < 3 || argc > 5) {
        std::fprintf(stderr, "usage: %s <seconds_between_samples> <camara_id: 0|1> [reference_raw_bgr_file|-] [dump_blocks_dir]\n", argv[0]);
        return 2;
    }

    char* fin = nullptr;
    const double segundos = std::strtod(argv[1], &fin);
    if (fin == argv[1] || *fin != '\0' || !(segundos > 0.0)) {
        std::fprintf(stderr, "invalid seconds_between_samples: %s\n", argv[1]);
        return 2;
    }

    char* fin_cam = nullptr;
    const long camara_id = std::strtol(argv[2], &fin_cam, 10);
    if (fin_cam == argv[2] || *fin_cam != '\0' || (camara_id != 0 && camara_id != 1)) {
        std::fprintf(stderr, "invalid camara_id (expected 0 or 1): %s\n", argv[2]);
        return 2;
    }

    const std::vector<PuntoROI>& roi = (camara_id == 0) ? ROI_CAM0 : ROI_CAM1;
    int rx_min = 0, ry_min = 0, rx_max = 0, ry_max = 0;
    obtener_limites_roi(roi, rx_min, ry_min, rx_max, ry_max);
    reiniciar_fondo_columna((int)camara_id);

    const bool con_referencia = (argc >= 4) && std::string(argv[3]) != "-";
    const std::string dir_volcado = (argc == 5) ? std::string(argv[4]) : std::string();
    if (!dir_volcado.empty() && !con_referencia) {
        std::fprintf(stderr, "block dump needs a fixed reference (argv[3])\n");
        return 2;
    }

    if (con_referencia) {
        std::FILE* ref = std::fopen(argv[3], "rb");
        if (ref == nullptr) {
            std::fprintf(stderr, "cannot open reference file: %s\n", argv[3]);
            return 2;
        }
        std::vector<uint8_t> ref_frame(kBytesFrame);
        size_t leidos_ref = std::fread(ref_frame.data(), 1, kBytesFrame, ref);
        std::fclose(ref);
        if (leidos_ref != kBytesFrame) {
            std::fprintf(stderr, "reference file must hold one 1920x1080 bgr24 frame (%zu bytes): %s\n", kBytesFrame, argv[3]);
            return 2;
        }
        fijar_referencia_columna((int)camara_id, ref_frame.data(), kPitch, rx_min, ry_min, rx_max, ry_max);
    }

    std::vector<uint8_t> frame(kBytesFrame);
    std::printf("t_seconds,score,obstruida\n");

    for (long n = 0;; ++n) {
        size_t leidos = std::fread(frame.data(), 1, kBytesFrame, stdin);
        if (leidos == 0) break;
        if (leidos != kBytesFrame) {
            std::fprintf(stderr, "warning: partial frame at sample %ld ignored (%zu bytes)\n", n, leidos);
            break;
        }
        ResultadoColumna r = calcular_cambio_base_columna((int)camara_id, frame.data(), kPitch,
                                                          rx_min, ry_min, rx_max, ry_max);
        std::printf("%.3f,%.6f,%d\n", n * segundos, r.score, r.obstruida ? 1 : 0);
        if (!dir_volcado.empty() && n < kMuestrasVolcado) {
            char nombre[32];
            std::snprintf(nombre, sizeof nombre, "/s%03ld.tsv", n);
            if (!volcar_bloques(dir_volcado + nombre, (int)camara_id, frame.data(), kPitch,
                                rx_min, ry_min, rx_max, ry_max)) {
                std::fprintf(stderr, "block dump failed at sample %ld (dir missing or no fixed reference)\n", n);
                return 2;
            }
        }
    }
    std::fflush(stdout);
    return 0;
}
