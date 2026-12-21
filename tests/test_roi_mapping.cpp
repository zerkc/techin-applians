// Host-side tests for src/roi_mapping.hpp. Pure mapping of column ROI polygons from the
// per-camera 1920x1080 space (nvdsanalytics config-width/height) into mosaic space.
// No GStreamer, libjpeg, curl or OpenCV is touched.
//
// Build and run from the repository root:
//   g++ -std=c++11 -Wall -Wextra -pthread -o build/test_roi_mapping tests/test_roi_mapping.cpp && ./build/test_roi_mapping
// Sanitizer run (out-of-bounds and undefined behavior checks):
//   g++ -std=c++11 -Wall -Wextra -fsanitize=address,undefined -o build/test_roi_mapping_asan tests/test_roi_mapping.cpp && ./build/test_roi_mapping_asan
//
// Do not compile with -DNDEBUG: the asserts below would be compiled out.

#include <cassert>
#include <climits>
#include <cstddef>
#include <utility>
#include <vector>
#include "../src/align_capture.hpp"
#include "../src/roi_mapping.hpp"

typedef std::pair<int, int> Pt;
typedef std::vector<Pt> Poly;

// Builds a polygon from a flat list of x0,y0,x1,y1,... values.
static Poly flat(const int* v, std::size_t n) {
    Poly p;
    for (std::size_t i = 0; i + 1 < n; i += 2) p.push_back(Pt(v[i], v[i + 1]));
    return p;
}

// The v2 analytics polygons for the 1x2 layout (roi-columna, config space 1920x1080).
static const int kCam0V2[] = {405, 520, 585, 410, 715, 475, 515, 600};
static const int kCam1V2[] = {1200, 300, 1300, 235, 1500, 295, 1410, 385};

int main() {
    // ---- 1x2 grid, v2 polygons (the evidence case from odd/tasks/column-roi-scale.md) ----
    {
        // cam0: tile {0,0,960,1080}. x halved (ties round up: 202.5 -> 203), y unchanged.
        Poly cam0 = flat(kCam0V2, 8);
        std::vector<Pt> m = roi_config_to_mosaic(cam0, 0, 2, 1920, 1080);
        assert(m.size() == 4);
        assert(m[0] == Pt(203, 520));
        assert(m[1] == Pt(293, 410));
        assert(m[2] == Pt(358, 475));
        assert(m[3] == Pt(258, 600));
    }
    {
        // cam1: tile {960,0,960,1080}. x = 960 + x/2, y unchanged -> about 1560..1710.
        Poly cam1 = flat(kCam1V2, 8);
        std::vector<Pt> m = roi_config_to_mosaic(cam1, 1, 2, 1920, 1080);
        assert(m.size() == 4);
        assert(m[0] == Pt(1560, 300));
        assert(m[1] == Pt(1610, 235));
        assert(m[2] == Pt(1710, 295));
        assert(m[3] == Pt(1665, 385));
        for (std::size_t i = 0; i < m.size(); ++i) {
            assert(m[i].first >= 1560 && m[i].first <= 1710);
        }
    }
    {
        // The mapped polygon, translated to tile-local coordinates by the ALIGN helper, must come back
        // to the scaled config values: the conversion is applied once, the tile offset is removed later.
        Poly cam1 = flat(kCam1V2, 8);
        AlignRect tile = align_tile_rect(1, 1, 2, 1920, 1080);
        std::vector<Pt> local = align_polygon_to_tile(roi_config_to_mosaic(cam1, 1, 2, 1920, 1080), tile);
        assert(local.size() == 4);
        assert(local[0] == Pt(600, 300));
        assert(local[2] == Pt(750, 295));
    }

    // ---- Single camera: the tile is the whole mosaic, so the mapping is the identity ----
    {
        Poly poly = flat(kCam0V2, 8);
        std::vector<Pt> m = roi_config_to_mosaic(poly, 0, 1, 1920, 1080);
        assert(m == poly);
    }

    // ---- 2x2 grid (CAMERA_COUNT=4): tiles are 960x540 ----
    {
        Poly corner = Poly(1, Pt(960, 540));
        // index 0: top-left tile {0,0,960,540}
        assert(roi_config_to_mosaic(corner, 0, 4, 1920, 1080)[0] == Pt(480, 270));
        // index 1: top-right tile {960,0,960,540}; config (1920,1080) is the bottom-right corner of the config
        std::vector<Pt> tr = roi_config_to_mosaic(Poly(1, Pt(1920, 1080)), 1, 4, 1920, 1080);
        assert(tr[0] == Pt(1920, 540));
        // index 2: bottom-left tile {0,540,960,540}
        assert(roi_config_to_mosaic(Poly(1, Pt(0, 0)), 2, 4, 1920, 1080)[0] == Pt(0, 540));
        // index 3: bottom-right tile {960,540,960,540}
        assert(roi_config_to_mosaic(corner, 3, 4, 1920, 1080)[0] == Pt(1440, 810));
    }

    // ---- Property: points inside the config area stay inside their tile ----
    {
        const int layouts[] = {1, 2, 3, 4};
        for (std::size_t li = 0; li < 4; ++li) {
            int cams = layouts[li];
            for (int idx = 0; idx < cams; ++idx) {
                int rows = 1, cols = 1;
                envcfg::tiler_grid(cams, rows, cols);
                AlignRect tile = align_tile_rect(idx, rows, cols, 1920, 1080);
                for (int x = 0; x <= 1920; x += 160) {
                    for (int y = 0; y <= 1080; y += 135) {
                        std::vector<Pt> m = roi_config_to_mosaic(Poly(1, Pt(x, y)), idx, cams, 1920, 1080);
                        assert(m.size() == 1);
                        assert(m[0].first >= tile.x && m[0].first <= tile.x + tile.w);
                        assert(m[0].second >= tile.y && m[0].second <= tile.y + tile.h);
                    }
                }
            }
        }
    }

    // ---- Invalid input: empty result, never a silently unconverted polygon ----
    {
        assert(roi_config_to_mosaic(Poly(), 0, 2, 1920, 1080).empty());          // no points
        assert(roi_config_to_mosaic(flat(kCam0V2, 8), -1, 2, 1920, 1080).empty());  // negative index
        assert(roi_config_to_mosaic(flat(kCam0V2, 8), 2, 2, 1920, 1080).empty());   // index == camera_count
        assert(roi_config_to_mosaic(flat(kCam0V2, 8), 0, 0, 1920, 1080).empty());   // no cameras
        assert(roi_config_to_mosaic(flat(kCam0V2, 8), 0, 2, 1920, 1080, 0, 1080).empty());   // config width 0
        assert(roi_config_to_mosaic(flat(kCam0V2, 8), 0, 2, 1920, 1080, 1920, -1).empty());  // config height < 0
        assert(roi_config_to_mosaic(flat(kCam0V2, 8), 0, 2, 0, 0, 1920, 1080).empty());  // mosaic 0x0
    }
    {
        // Overflow of the mapped value: 2147483647 * 1920 / 1 does not fit an int -> empty.
        int v[] = {INT_MAX, 0};
        assert(roi_config_to_mosaic(flat(v, 2), 0, 1, 1920, 1080, 1, 1).empty());
    }
    {
        // Large but representable value: 2147483647 * 960 / 1920 = 1073741823.5 -> 1073741824, plus tile x 960.
        int v[] = {INT_MAX, 300};
        std::vector<Pt> m = roi_config_to_mosaic(flat(v, 2), 1, 2, 1920, 1080);
        assert(m.size() == 1);
        assert(m[0] == Pt(1073742784, 300));
    }

    return 0;
}
