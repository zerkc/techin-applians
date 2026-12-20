// Standalone host test for the column obstruction detector (block NCC + temporal persistence).
// Build & run:
//   g++ -std=c++17 -O2 tests/test_analitica_columna.cpp -o /tmp/test_columna && /tmp/test_columna

#include "../src/analitica_columna.hpp"

#include <cstdio>
#include <cstdlib>
#include <vector>

static const int FRAME_W = 1920;
static const int FRAME_H = 1080;
static const int PITCH = FRAME_W * 3;

// Object patch: 100x70 px, fully inside ROI_CAM0 (x 1240..1339, y 440..509).
static const int OBJ_X0 = 1240, OBJ_X1 = 1340, OBJ_Y0 = 440, OBJ_Y1 = 510;

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond, msg)                                                        \
    do {                                                                        \
        ++g_checks;                                                             \
        if (!(cond)) {                                                          \
            ++g_failures;                                                       \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, msg);         \
        }                                                                       \
    } while (0)

// Deterministic pseudo-random hash (no rand(), so results are reproducible).
static uint32_t hash_pixel(int x, int y, int c, uint32_t seed) {
    uint32_t h = seed;
    h ^= (uint32_t)x * 73856093u;
    h ^= (uint32_t)y * 19349663u;
    h ^= (uint32_t)c * 83492791u;
    h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
    return h;
}

// Base floor: strongly textured, fixed for the whole run.
static uint8_t floor_base(int x, int y, int c) {
    return (uint8_t)(40 + hash_pixel(x, y, c, 0xA5A5u) % 100);   // 40..139
}

struct Scene {
    double gain_b = 1.0, gain_g = 1.0, gain_r = 1.0;  // per-channel gain (brightness / tint)
    bool half_shadow = false;                          // hard shadow on the right half of the frame
    double shadow_factor = 0.4;
    bool object = false;                               // textured object patch (different texture)
};

static uint8_t clamp8(double v) {
    if (v < 0) return 0;
    if (v > 255) return 255;
    return (uint8_t)(v + 0.5);
}

// Render a 1920x1080 BGR frame.
static void render(std::vector<uint8_t>& frame, const Scene& s) {
    frame.assign((size_t)PITCH * FRAME_H, 0);
    for (int y = 0; y < FRAME_H; ++y) {
        for (int x = 0; x < FRAME_W; ++x) {
            bool in_object = s.object && x >= OBJ_X0 && x < OBJ_X1 && y >= OBJ_Y0 && y < OBJ_Y1;
            bool in_shadow = s.half_shadow && x >= 1285;
            for (int c = 0; c < 3; ++c) {                 // BGR order: 0=B 1=G 2=R
                double v = in_object ? (double)(40 + hash_pixel(x, y, c, 0x3C3Cu) % 100)
                                     : (double)floor_base(x, y, c);
                double gain = (c == 0) ? s.gain_b : (c == 1) ? s.gain_g : s.gain_r;
                v *= gain;
                if (in_shadow) v *= s.shadow_factor;
                frame[(size_t)y * PITCH + (size_t)x * 3 + c] = clamp8(v);
            }
        }
    }
}

// Mirrors the call site in probes.hpp: ROI bbox, then the detector.
static ResultadoColumna evaluate(int cam, const std::vector<uint8_t>& frame,
                                 const std::vector<RectPersona>* personas = nullptr) {
    const std::vector<PuntoROI>& roi = (cam == 0) ? ROI_CAM0 : ROI_CAM1;
    int rx_min, ry_min, rx_max, ry_max;
    obtener_limites_roi(roi, rx_min, ry_min, rx_max, ry_max);
    std::vector<uint8_t> copy(frame);  // the detector takes a non-const pointer
    return calcular_cambio_base_columna(cam, copy.data(), PITCH, rx_min, ry_min, rx_max, ry_max, personas);
}

// Mirrors the call site: captures the fixed empty-column reference from one frame.
static void fijar(int cam, const std::vector<uint8_t>& frame) {
    const std::vector<PuntoROI>& roi = (cam == 0) ? ROI_CAM0 : ROI_CAM1;
    int rx_min, ry_min, rx_max, ry_max;
    obtener_limites_roi(roi, rx_min, ry_min, rx_max, ry_max);
    std::vector<uint8_t> copy(frame);
    fijar_referencia_columna(cam, copy.data(), PITCH, rx_min, ry_min, rx_max, ry_max);
}

// ---------------------------------------------------------------- scenarios

static void test_illumination_no_false_positives() {
    std::printf("[illumination] brightness x0.5 / x1.5 / tint / hard shadow on empty floor\n");
    std::vector<uint8_t> frame;

    reiniciar_fondo_columna(0);
    render(frame, Scene{});
    ResultadoColumna r = evaluate(0, frame);       // initialization call
    CHECK(!r.obstruida, "init call must not be obstructed");
    CHECK(r.score == 0.0, "init call must return score 0");

    for (int i = 0; i < 5; ++i) {
        Scene s; s.gain_b = s.gain_g = s.gain_r = 0.5;
        render(frame, s);
        r = evaluate(0, frame);
        CHECK(!r.obstruida, "brightness x0.5 must not obstruct");
    }

    reiniciar_fondo_columna(0);
    render(frame, Scene{});
    evaluate(0, frame);
    for (int i = 0; i < 5; ++i) {
        Scene s; s.gain_b = s.gain_g = s.gain_r = 1.5;
        render(frame, s);
        r = evaluate(0, frame);
        CHECK(!r.obstruida, "brightness x1.5 must not obstruct");
    }

    reiniciar_fondo_columna(0);
    render(frame, Scene{});
    evaluate(0, frame);
    for (int i = 0; i < 5; ++i) {
        Scene s; s.gain_b = 1.25; s.gain_g = 1.0; s.gain_r = 0.75;   // colour tint
        render(frame, s);
        r = evaluate(0, frame);
        CHECK(!r.obstruida, "colour tint must not obstruct");
    }

    reiniciar_fondo_columna(0);
    render(frame, Scene{});
    evaluate(0, frame);
    for (int i = 0; i < 5; ++i) {
        Scene s; s.half_shadow = true; s.shadow_factor = 0.4;        // hard half-ROI shadow
        render(frame, s);
        r = evaluate(0, frame);
        CHECK(!r.obstruida, "hard shadow x0.4 must not obstruct");
    }
    std::printf("  done\n");
}

static void test_object_persistence_and_no_absorption() {
    std::printf("[object] textured patch: 3 candidates to obstruct, held, cleared after 2 clean\n");
    std::vector<uint8_t> frame;
    reiniciar_fondo_columna(0);
    render(frame, Scene{});
    evaluate(0, frame);                              // initialize on empty floor

    Scene with_object; with_object.object = true;
    render(frame, with_object);

    ResultadoColumna r1 = evaluate(0, frame);        // candidate #1
    std::printf("  info: object sample 1 score=%.3f\n", r1.score);
    CHECK(!r1.obstruida, "object sample 1 must not be obstructed yet");
    CHECK(r1.score >= 0.15, "object sample 1 must be a candidate (score >= 0.15)");

    ResultadoColumna r2 = evaluate(0, frame);        // candidate #2
    CHECK(!r2.obstruida, "object sample 2 must not be obstructed yet");

    ResultadoColumna r3 = evaluate(0, frame);        // candidate #3
    CHECK(r3.obstruida, "object sample 3 must set obstructed");

    // Object kept in place: must stay obstructed, i.e. it was not absorbed into the reference.
    for (int i = 0; i < 5; ++i) {
        ResultadoColumna r = evaluate(0, frame);
        CHECK(r.obstruida, "object must stay obstructed while present (not absorbed)");
        CHECK(r.score >= 0.15, "score must stay above candidate threshold while object present");
    }

    // Object removed: one clean sample is not enough to clear.
    render(frame, Scene{});
    ResultadoColumna c1 = evaluate(0, frame);
    CHECK(c1.obstruida, "one clean sample must not clear obstruction");
    CHECK(c1.score < 0.05, "clean floor score must be near zero");

    ResultadoColumna c2 = evaluate(0, frame);        // second clean sample clears
    CHECK(!c2.obstruida, "two clean samples must clear obstruction");
    std::printf("  done\n");
}

static void test_clean_sample_resets_candidate_streak() {
    std::printf("[persistence] a clean sample resets the candidate streak\n");
    std::vector<uint8_t> frame;
    reiniciar_fondo_columna(0);
    render(frame, Scene{});
    evaluate(0, frame);

    Scene with_object; with_object.object = true;
    render(frame, with_object);
    evaluate(0, frame);                              // candidate 1
    evaluate(0, frame);                              // candidate 2

    render(frame, Scene{});
    ResultadoColumna clean = evaluate(0, frame);     // breaks the streak
    CHECK(!clean.obstruida, "clean sample must not obstruct");

    render(frame, with_object);
    ResultadoColumna r = evaluate(0, frame);         // candidate 1 again, not 3
    CHECK(!r.obstruida, "streak must restart: only 1 candidate after a clean sample");
    std::printf("  done\n");
}

static void test_cameras_have_independent_state() {
    std::printf("[cameras] cam0 and cam1 keep independent state and references\n");
    std::vector<uint8_t> frame;
    reiniciar_fondo_columna(0);
    reiniciar_fondo_columna(1);
    render(frame, Scene{});
    evaluate(0, frame);
    evaluate(1, frame);

    // Object placed inside ROI_CAM0 only.
    Scene with_object; with_object.object = true;
    render(frame, with_object);
    evaluate(0, frame);
    evaluate(0, frame);
    ResultadoColumna r0 = evaluate(0, frame);
    CHECK(r0.obstruida, "cam0 must be obstructed after 3 candidates");

    // The patch lies outside ROI_CAM1, so cam1 must still see a clean floor.
    ResultadoColumna r1 = evaluate(1, frame);
    CHECK(!r1.obstruida, "cam1 must not be obstructed by an object in cam0 ROI");
    std::printf("  done\n");
}

// ---- Phase 2: fixed empty-column reference and person mask ------------------

static void test_fixed_reference_detects_object_present_at_start() {
    std::printf("[fixed] object already on the base at the first detector call is flagged at sample 3\n");
    std::vector<uint8_t> frame;
    reiniciar_fondo_columna(0);
    render(frame, Scene{});
    fijar(0, frame);                                 // empty floor = fixed reference

    Scene with_object; with_object.object = true;
    render(frame, with_object);

    ResultadoColumna r1 = evaluate(0, frame);        // first detector call: must NOT re-initialize
    CHECK(r1.score >= 0.15, "first call with fixed reference must evaluate the object (score >= 0.15)");
    CHECK(!r1.obstruida, "fixed reference: object sample 1 must not be obstructed yet");
    ResultadoColumna r2 = evaluate(0, frame);
    CHECK(!r2.obstruida, "fixed reference: object sample 2 must not be obstructed yet");
    ResultadoColumna r3 = evaluate(0, frame);
    CHECK(r3.obstruida, "fixed reference: object sample 3 must set obstructed");
    for (int i = 0; i < 5; ++i) {
        ResultadoColumna r = evaluate(0, frame);
        CHECK(r.obstruida, "fixed reference: object must stay obstructed for 5 more samples");
    }
    std::printf("  done\n");
}

static void test_fixed_reference_illumination_stays_clean() {
    std::printf("[fixed] brightness / tint / hard shadow on empty floor stay clean with fixed reference\n");
    std::vector<uint8_t> frame;
    struct Caso { const char* nombre; Scene s; };
    Scene b05; b05.gain_b = b05.gain_g = b05.gain_r = 0.5;
    Scene b15; b15.gain_b = b15.gain_g = b15.gain_r = 1.5;
    Scene tinte; tinte.gain_b = 1.25; tinte.gain_g = 1.0; tinte.gain_r = 0.75;
    Scene sombra; sombra.half_shadow = true; sombra.shadow_factor = 0.4;
    const Caso casos[] = {{"brightness x0.5", b05}, {"brightness x1.5", b15},
                          {"tint", tinte}, {"hard shadow x0.4", sombra}};
    for (const Caso& c : casos) {
        reiniciar_fondo_columna(0);
        render(frame, Scene{});
        fijar(0, frame);
        for (int i = 0; i < 5; ++i) {
            render(frame, c.s);
            ResultadoColumna r = evaluate(0, frame);
            std::printf("  info: %s sample %d score=%.3f\n", c.nombre, i + 1, r.score);
            CHECK(!r.obstruida, "fixed reference: illumination change must not obstruct");
        }
    }
    std::printf("  done\n");
}

static void test_person_mask_indeterminate_keeps_streak() {
    std::printf("[mask] person rects: >60%% masked = indeterminate (streak unchanged)\n");
    std::vector<uint8_t> frame;
    reiniciar_fondo_columna(0);
    render(frame, Scene{});
    fijar(0, frame);

    Scene with_object; with_object.object = true;
    render(frame, with_object);
    evaluate(0, frame);                              // candidate 1
    evaluate(0, frame);                              // candidate 2

    // Person rect covering the whole ROI bbox (+ margin): every block masked => indeterminate.
    const std::vector<RectPersona> cubre_todo = {{1000, 300, 1500, 700}};
    ResultadoColumna ind = evaluate(0, frame, &cubre_todo);
    CHECK(ind.indeterminada, "fully masked sample must be indeterminate");
    CHECK(!ind.obstruida, "indeterminate sample must not set obstructed (streak must not advance)");

    // Next unmasked object sample is candidate 3 => obstructed. A reset or a skipped streak would fail here.
    ResultadoColumna r3 = evaluate(0, frame);
    CHECK(r3.obstruida, "after indeterminate sample, the 3rd real candidate must obstruct");

    // A person rect far from the ROI masks nothing: sample is evaluated normally.
    const std::vector<RectPersona> lejos = {{0, 0, 100, 100}};
    ResultadoColumna normal = evaluate(0, frame, &lejos);
    CHECK(!normal.indeterminada, "person rect outside ROI must not make the sample indeterminate");
    CHECK(normal.obstruida, "obstruction must hold on an evaluated candidate sample");
    std::printf("  done\n");
}

static void test_reiniciar_clears_fixed_reference() {
    std::printf("[fixed] reiniciar_fondo_columna clears the fixed flag (learn-first-frame resumes)\n");
    std::vector<uint8_t> frame;
    reiniciar_fondo_columna(0);
    render(frame, Scene{});
    fijar(0, frame);
    reiniciar_fondo_columna(0);

    Scene with_object; with_object.object = true;
    render(frame, with_object);
    ResultadoColumna init = evaluate(0, frame);      // re-learned as background
    CHECK(init.score == 0.0, "after reiniciar, first call must re-initialize (score 0)");
    for (int i = 0; i < 4; ++i) {
        ResultadoColumna r = evaluate(0, frame);
        CHECK(!r.obstruida, "after reiniciar, object learned as background must not obstruct");
    }
    std::printf("  done\n");
}

// ---- Phase 3: caller-supplied ROI polygon (config-driven) --------------------

// Jetson02 v2 stream-0 polygon from analytics/v2/config_nvdsanalytics.txt. Far from ROI_CAM0 (x 1120..1450).
static const std::vector<PuntoROI> ROI_JETSON02_CAM0 = {{405, 520}, {585, 410}, {715, 475}, {515, 600}};

// Overwrites the rectangle [x0, x1) x [y0, y1) with the textured object pattern.
static void paint_patch(std::vector<uint8_t>& frame, int x0, int x1, int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            for (int c = 0; c < 3; ++c) {
                frame[(size_t)y * PITCH + (size_t)x * 3 + c] = (uint8_t)(40 + hash_pixel(x, y, c, 0x3C3Cu) % 100);
            }
        }
    }
}

// Mirrors the call site after the change: bbox of the polygon, polygon passed as the optional argument.
static ResultadoColumna evaluate_poligono(int cam, const std::vector<uint8_t>& frame, const std::vector<PuntoROI>& roi) {
    int rx_min, ry_min, rx_max, ry_max;
    obtener_limites_roi(roi, rx_min, ry_min, rx_max, ry_max);
    std::vector<uint8_t> copy(frame);
    return calcular_cambio_base_columna(cam, copy.data(), PITCH, rx_min, ry_min, rx_max, ry_max, nullptr, &roi);
}

static void test_custom_polygon_detects_object_inside_it() {
    std::printf("[polygon] Jetson02 v2 stream-0 polygon is sampled and an object inside it is flagged\n");
    std::vector<uint8_t> frame;
    reiniciar_fondo_columna(0);
    render(frame, Scene{});
    evaluate_poligono(0, frame, ROI_JETSON02_CAM0);  // first call learns the empty floor

    paint_patch(frame, 480, 660, 460, 560);         // textured object centred in the polygon
    ResultadoColumna r1 = evaluate_poligono(0, frame, ROI_JETSON02_CAM0);
    CHECK(r1.score >= 0.15, "custom polygon: object sample 1 must be a candidate (score >= 0.15)");
    CHECK(!r1.obstruida, "custom polygon: object sample 1 must not be obstructed yet");
    ResultadoColumna r2 = evaluate_poligono(0, frame, ROI_JETSON02_CAM0);
    CHECK(!r2.obstruida, "custom polygon: object sample 2 must not be obstructed yet");
    ResultadoColumna r3 = evaluate_poligono(0, frame, ROI_JETSON02_CAM0);
    CHECK(r3.obstruida, "custom polygon: object sample 3 must set obstructed");
    std::printf("  done\n");
}

static void test_default_roi_has_no_valid_samples_inside_jetson02_bbox() {
    std::printf("[polygon] old default ROI_CAM0 with the Jetson02 bbox: no valid sample, the same object is never flagged\n");
    std::vector<uint8_t> frame;
    reiniciar_fondo_columna(0);
    render(frame, Scene{});
    int rx_min, ry_min, rx_max, ry_max;
    obtener_limites_roi(ROI_JETSON02_CAM0, rx_min, ry_min, rx_max, ry_max);
    std::vector<uint8_t> copy(frame);
    calcular_cambio_base_columna(0, copy.data(), PITCH, rx_min, ry_min, rx_max, ry_max);  // no polygon: ROI_CAM0

    paint_patch(frame, 480, 660, 460, 560);
    for (int i = 0; i < 5; ++i) {
        std::vector<uint8_t> c2(frame);
        ResultadoColumna r = calcular_cambio_base_columna(0, c2.data(), PITCH, rx_min, ry_min, rx_max, ry_max);
        CHECK(r.score == 0.0, "default ROI with foreign bbox must evaluate no block (score 0)");
        CHECK(!r.obstruida, "default ROI with foreign bbox must never obstruct");
    }
    std::printf("  done\n");
}

static void test_fixed_reference_uses_custom_polygon() {
    std::printf("[polygon] fijar_referencia_columna with a polygon: object present at start is flagged at sample 3\n");
    std::vector<uint8_t> frame;
    reiniciar_fondo_columna(0);
    render(frame, Scene{});
    int rx_min, ry_min, rx_max, ry_max;
    obtener_limites_roi(ROI_JETSON02_CAM0, rx_min, ry_min, rx_max, ry_max);
    std::vector<uint8_t> copy(frame);
    fijar_referencia_columna(0, copy.data(), PITCH, rx_min, ry_min, rx_max, ry_max, &ROI_JETSON02_CAM0);

    paint_patch(frame, 480, 660, 460, 560);
    ResultadoColumna r1 = evaluate_poligono(0, frame, ROI_JETSON02_CAM0);
    CHECK(r1.score >= 0.15, "fixed custom polygon: first call must evaluate the object (score >= 0.15)");
    ResultadoColumna r2 = evaluate_poligono(0, frame, ROI_JETSON02_CAM0);
    CHECK(!r2.obstruida, "fixed custom polygon: object sample 2 must not be obstructed yet");
    ResultadoColumna r3 = evaluate_poligono(0, frame, ROI_JETSON02_CAM0);
    CHECK(r3.obstruida, "fixed custom polygon: object sample 3 must set obstructed");
    std::printf("  done\n");
}

int main() {
    test_illumination_no_false_positives();
    test_object_persistence_and_no_absorption();
    test_clean_sample_resets_candidate_streak();
    test_cameras_have_independent_state();
    test_fixed_reference_detects_object_present_at_start();
    test_fixed_reference_illumination_stays_clean();
    test_person_mask_indeterminate_keeps_streak();
    test_reiniciar_clears_fixed_reference();
    test_custom_polygon_detects_object_inside_it();
    test_default_roi_has_no_valid_samples_inside_jetson02_bbox();
    test_fixed_reference_uses_custom_polygon();

    std::printf("\n%d checks, %d failed\n", g_checks, g_failures);
    return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
