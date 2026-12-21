// Host-side tests for src/align_capture.hpp. Pure helpers only: tile geometry, tile copy,
// polygon translation, polygon outline drawing on a BGR buffer, and fixed capture file names.
// No GStreamer, libjpeg, curl or OpenCV is touched.
//
// Build and run from the repository root:
//   g++ -std=c++11 -Wall -Wextra -pthread -o build/test_align_capture tests/test_align_capture.cpp && ./build/test_align_capture
// Sanitizer run (out-of-bounds and undefined behavior checks):
//   g++ -std=c++11 -Wall -Wextra -fsanitize=address,undefined -o build/test_align_capture_asan tests/test_align_capture.cpp && ./build/test_align_capture_asan
//
// Do not compile with -DNDEBUG: the asserts below would be compiled out.

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>
#include "../src/align_capture.hpp"

typedef std::pair<int, int> Pt;

// Returns true when the rect equals {x, y, w, h}.
static bool rect_is(const AlignRect& r, int x, int y, int w, int h) {
    return r.x == x && r.y == y && r.w == w && r.h == h;
}

// Pixel accessors for a tightly packed BGR buffer with pitch = width * 3.
static bool pixel_is_red(const std::vector<uint8_t>& img, int width, int x, int y) {
    const std::size_t i = (static_cast<std::size_t>(y) * width + x) * 3;
    return img[i] == 0 && img[i + 1] == 0 && img[i + 2] == 255;
}

static bool pixel_is_black(const std::vector<uint8_t>& img, int width, int x, int y) {
    const std::size_t i = (static_cast<std::size_t>(y) * width + x) * 3;
    return img[i] == 0 && img[i + 1] == 0 && img[i + 2] == 0;
}

int main() {
    // ---- align_tile_rect: 1 row x 2 cols on 1920x1080 (2-camera tiler) ----
    {
        AlignRect a = align_tile_rect(0, 1, 2, 1920, 1080);
        assert(rect_is(a, 0, 0, 960, 1080));
        AlignRect b = align_tile_rect(1, 1, 2, 1920, 1080);
        assert(rect_is(b, 960, 0, 960, 1080));
    }

    // ---- align_tile_rect: 2 rows x 2 cols, row-major indexing ----
    {
        assert(rect_is(align_tile_rect(0, 2, 2, 1920, 1080), 0, 0, 960, 540));
        assert(rect_is(align_tile_rect(1, 2, 2, 1920, 1080), 960, 0, 960, 540));
        assert(rect_is(align_tile_rect(2, 2, 2, 1920, 1080), 0, 540, 960, 540));
        assert(rect_is(align_tile_rect(3, 2, 2, 1920, 1080), 960, 540, 960, 540));
    }

    // ---- align_tile_rect: invalid input returns the empty rect ----
    {
        assert(rect_is(align_tile_rect(-1, 1, 2, 1920, 1080), 0, 0, 0, 0));   // negative index
        assert(rect_is(align_tile_rect(2, 1, 2, 1920, 1080), 0, 0, 0, 0));    // index == rows*cols
        assert(rect_is(align_tile_rect(4, 2, 2, 1920, 1080), 0, 0, 0, 0));    // index past the end
        assert(rect_is(align_tile_rect(0, 0, 2, 1920, 1080), 0, 0, 0, 0));    // rows <= 0
        assert(rect_is(align_tile_rect(0, -1, 2, 1920, 1080), 0, 0, 0, 0));
        assert(rect_is(align_tile_rect(0, 1, 0, 1920, 1080), 0, 0, 0, 0));    // cols <= 0
        assert(rect_is(align_tile_rect(0, 1, -2, 1920, 1080), 0, 0, 0, 0));
        assert(rect_is(align_tile_rect(0, 1, 2, 0, 1080), 0, 0, 0, 0));       // mosaic dims <= 0
        assert(rect_is(align_tile_rect(0, 1, 2, 1920, 0), 0, 0, 0, 0));
        assert(rect_is(align_tile_rect(0, 1, 2, -1920, 1080), 0, 0, 0, 0));
    }

    // ---- align_copy_tile: tightly packed copy honoring the source pitch ----
    {
        // Source is 4x3 BGR with a row pitch of 6 px (padding bytes set to 0xEE).
        // Pixel (x, y) holds B = x, G = y, R = x + 10 * y.
        const int SW = 4, SH = 3, PITCH_PX = 6;
        std::vector<uint8_t> src(static_cast<std::size_t>(PITCH_PX) * SH * 3, 0xEE);
        for (int y = 0; y < SH; ++y) {
            for (int x = 0; x < SW; ++x) {
                std::size_t i = (static_cast<std::size_t>(y) * PITCH_PX + x) * 3;
                src[i] = static_cast<uint8_t>(x);
                src[i + 1] = static_cast<uint8_t>(y);
                src[i + 2] = static_cast<uint8_t>(x + 10 * y);
            }
        }
        const int pitch = PITCH_PX * 3;

        // Tile at (1, 1), size 2x2: the bottom-right block of the source.
        AlignRect tile = {1, 1, 2, 2};
        std::vector<uint8_t> out = align_copy_tile(src.data(), pitch, tile);
        assert(out.size() == static_cast<std::size_t>(2 * 2 * 3));
        // (1,1): B=1 G=1 R=11
        assert(out[0] == 1 && out[1] == 1 && out[2] == 11);
        // (2,1): B=2 G=1 R=12
        assert(out[3] == 2 && out[4] == 1 && out[5] == 12);
        // (1,2): B=1 G=2 R=21
        assert(out[6] == 1 && out[7] == 2 && out[8] == 21);
        // (2,2): B=2 G=2 R=22
        assert(out[9] == 2 && out[10] == 2 && out[11] == 22);
        // No padding byte leaked into the copy.
        for (std::size_t i = 0; i < out.size(); ++i) {
            assert(out[i] != 0xEE);
        }

        // Full-frame copy keeps every pixel in row-major order.
        AlignRect whole = {0, 0, SW, SH};
        std::vector<uint8_t> all = align_copy_tile(src.data(), pitch, whole);
        assert(all.size() == static_cast<std::size_t>(SW * SH * 3));
        assert(all[(2 * SW + 3) * 3 + 2] == 3 + 20);  // pixel (3,2): R = 23
    }

    // ---- align_copy_tile: empty results for null source or empty tile ----
    {
        std::vector<uint8_t> src(64, 0);
        AlignRect ok = {0, 0, 2, 2};
        assert(align_copy_tile(nullptr, 6, ok).empty());
        AlignRect none = {0, 0, 0, 0};
        assert(align_copy_tile(src.data(), 6, none).empty());
    }

    // ---- align_polygon_to_tile: subtracts the tile origin, no clamping ----
    {
        std::vector<Pt> mosaic;
        mosaic.push_back(Pt(10, 20));
        mosaic.push_back(Pt(-5, 3));
        mosaic.push_back(Pt(0, 0));
        AlignRect tile = {4, 5, 960, 1080};
        std::vector<Pt> local = align_polygon_to_tile(mosaic, tile);
        assert(local.size() == 3);
        assert(local[0] == Pt(6, 15));
        assert(local[1] == Pt(-9, -2));  // outside the tile stays outside
        assert(local[2] == Pt(-4, -5));

        // Right-hand tile of a 1x2 mosaic: x shifts by 960.
        std::vector<Pt> right;
        right.push_back(Pt(1000, 500));
        std::vector<Pt> r = align_polygon_to_tile(right, align_tile_rect(1, 1, 2, 1920, 1080));
        assert(r.size() == 1 && r[0] == Pt(40, 500));

        std::vector<Pt> empty;
        assert(align_polygon_to_tile(empty, tile).empty());
    }

    // ---- align_draw_polygon: closed outline in solid red, interior untouched ----
    {
        const int W = 20, H = 20;
        std::vector<uint8_t> img(static_cast<std::size_t>(W) * H * 3, 0);
        std::vector<Pt> sq;
        sq.push_back(Pt(1, 1));
        sq.push_back(Pt(8, 1));
        sq.push_back(Pt(8, 8));
        sq.push_back(Pt(1, 8));
        align_draw_polygon(img, W, H, sq, 1);
        assert(pixel_is_red(img, W, 1, 1));    // first vertex
        assert(pixel_is_red(img, W, 8, 1));    // second vertex
        assert(pixel_is_red(img, W, 4, 1));    // top edge
        assert(pixel_is_red(img, W, 8, 5));    // right edge
        assert(pixel_is_red(img, W, 4, 8));    // bottom edge
        assert(pixel_is_red(img, W, 1, 4));    // closing edge back to the first vertex
        assert(pixel_is_black(img, W, 4, 4));  // interior is not filled
        assert(pixel_is_black(img, W, 19, 19));  // far-away pixel untouched
    }

    // ---- align_draw_polygon: thickness 3 widens the stroke by one pixel per side ----
    {
        const int W = 20, H = 20;
        std::vector<uint8_t> img(static_cast<std::size_t>(W) * H * 3, 0);
        std::vector<Pt> sq;
        sq.push_back(Pt(5, 5));
        sq.push_back(Pt(14, 5));
        sq.push_back(Pt(14, 14));
        sq.push_back(Pt(5, 14));
        align_draw_polygon(img, W, H, sq, 3);
        assert(pixel_is_red(img, W, 9, 5));    // on the line
        assert(pixel_is_red(img, W, 9, 4));    // one px above
        assert(pixel_is_red(img, W, 9, 6));    // one px below
        assert(pixel_is_black(img, W, 9, 2));  // well outside the stroke
        assert(pixel_is_black(img, W, 9, 9));  // interior
    }

    // ---- align_draw_polygon: segments crossing the image are clipped, not dropped ----
    {
        const int W = 16, H = 12;
        std::vector<uint8_t> img(static_cast<std::size_t>(W) * H * 3, 0);
        std::vector<Pt> seg;
        seg.push_back(Pt(-50, 5));
        seg.push_back(Pt(50, 5));   // closed 2-point polygon: the segment is drawn across the frame
        align_draw_polygon(img, W, H, seg, 1);
        assert(pixel_is_red(img, W, 0, 5));
        assert(pixel_is_red(img, W, 8, 5));
        assert(pixel_is_red(img, W, W - 1, 5));
        assert(pixel_is_black(img, W, 8, 4));
    }

    // ---- align_draw_polygon: far outside, negative and extreme points never write out of bounds ----
    {
        const int W = 16, H = 12;
        std::vector<uint8_t> img(static_cast<std::size_t>(W) * H * 3, 0);
        const int BIG = std::numeric_limits<int>::max();
        const int SMALL = std::numeric_limits<int>::min();
        std::vector<Pt> wild;
        wild.push_back(Pt(-1000, -1000));
        wild.push_back(Pt(100000, 5));
        wild.push_back(Pt(3, 100000));
        wild.push_back(Pt(-7, -7));
        wild.push_back(Pt(BIG, SMALL));
        wild.push_back(Pt(SMALL, BIG));
        align_draw_polygon(img, W, H, wild, 2);
        align_draw_polygon(img, W, H, wild, 0);    // thickness below 1 must not crash
        align_draw_polygon(img, W, H, wild, -5);

        std::vector<Pt> none;
        align_draw_polygon(img, W, H, none, 1);    // empty polygon: no-op

        // Degenerate and mismatched buffers are no-ops.
        std::vector<uint8_t> nothing;
        align_draw_polygon(nothing, 0, 0, wild, 1);
        std::vector<uint8_t> small(10, 0);
        align_draw_polygon(small, W, H, wild, 1);  // buffer smaller than width*height*3
        for (std::size_t i = 0; i < small.size(); ++i) {
            assert(small[i] == 0);
        }
    }

    // ---- align_tile_path: fixed name per camera, no double slash ----
    {
        assert(align_tile_path("align", 2) == "align/cam_2_tile_roi.jpg");
        assert(align_tile_path("align/", 2) == "align/cam_2_tile_roi.jpg");
        assert(align_tile_path("align", 0) == "align/cam_0_tile_roi.jpg");
    }

    // ---- align_azure_path: fixed name per camera, no double slash ----
    {
        assert(align_azure_path("align", 1) == "align/cam_1_azure.jpg");
        assert(align_azure_path("align/", 1) == "align/cam_1_azure.jpg");
        assert(align_azure_path("align", 3) == "align/cam_3_azure.jpg");
    }

    // ---- align_mosaic_path: one shared full-mosaic image, no double slash ----
    {
        assert(align_mosaic_path("align") == "align/mosaic_roi.jpg");
        assert(align_mosaic_path("align/") == "align/mosaic_roi.jpg");
    }

    // ---- AlignProgress: tracks which expected column channels are finished ----
    {
        std::vector<int> expected;
        expected.push_back(0);
        expected.push_back(1);
        AlignProgress p(expected);
        assert(p.expected_count() == 2);
        assert(p.finished_count() == 0);
        assert(!p.complete());
        assert(!p.is_finished(0));
        assert(p.pending().size() == 2 && p.pending()[0] == 0 && p.pending()[1] == 1);

        p.finish(1);
        assert(p.is_finished(1));
        assert(p.finished_count() == 1);
        assert(!p.complete());
        assert(p.pending().size() == 1 && p.pending()[0] == 0);

        // Finishing the same channel twice does not count twice.
        p.finish(1);
        assert(p.finished_count() == 1);

        p.finish(0);
        assert(p.complete());
        assert(p.finished_count() == 2);
        assert(p.pending().empty());
    }

    // ---- AlignProgress: indices that are not expected are ignored ----
    {
        std::vector<int> expected;
        expected.push_back(1);
        AlignProgress p(expected);
        p.finish(0);     // camera 0 has no column polygon in this setup
        p.finish(7);
        p.finish(-1);
        assert(p.finished_count() == 0);
        assert(!p.is_finished(0));
        assert(!p.complete());
        p.finish(1);
        assert(p.complete());
    }

    // ---- AlignProgress: no expected channels means complete at once (caller decides to exit) ----
    {
        AlignProgress none((std::vector<int>()));
        assert(none.expected_count() == 0);
        assert(none.complete());
        assert(none.pending().empty());

        AlignProgress default_built;
        assert(default_built.complete());
        assert(default_built.expected_count() == 0);
    }

    // ---- AlignProgress: a single channel completes on its own ----
    {
        std::vector<int> one;
        one.push_back(0);
        AlignProgress p(one);
        assert(!p.complete());
        p.finish(0);
        assert(p.complete());
    }

    return 0;
}
