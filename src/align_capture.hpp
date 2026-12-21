#ifndef ALIGN_CAPTURE_HPP
#define ALIGN_CAPTURE_HPP

// Pure helpers for the align capture mode (make test-align).
// Header-only and dependency-free: no GStreamer, libjpeg, curl or OpenCV.
// Images are tightly packed BGR buffers unless a pitch is given explicitly.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// Axis-aligned rectangle in mosaic or image coordinates.
struct AlignRect {
    int x;
    int y;
    int w;
    int h;
};

// Rectangle of tile `index` in a row-major mosaic of `rows` x `cols` tiles.
// Returns {0,0,0,0} for invalid input (index outside [0, rows*cols), non-positive dims).
inline AlignRect align_tile_rect(int index, int rows, int cols, int mosaic_w, int mosaic_h) {
    AlignRect r = {0, 0, 0, 0};
    if (rows <= 0 || cols <= 0 || mosaic_w <= 0 || mosaic_h <= 0) {
        return r;
    }
    if (index < 0 || static_cast<long long>(index) >= static_cast<long long>(rows) * cols) {
        return r;
    }
    const int row = index / cols;
    const int col = index % cols;
    const int tile_w = mosaic_w / cols;
    const int tile_h = mosaic_h / rows;
    r.x = col * tile_w;
    r.y = row * tile_h;
    r.w = tile_w;
    r.h = tile_h;
    return r;
}

// Tightly packed BGR copy (pitch = tile.w * 3) of `tile` taken from `bgr`, whose row stride is `pitch` bytes.
// Returns an empty vector for a null source, a non-positive pitch, an empty tile or a negative origin.
// The caller must guarantee that the tile lies inside the source image.
inline std::vector<uint8_t> align_copy_tile(const uint8_t* bgr, int pitch, const AlignRect& tile) {
    std::vector<uint8_t> out;
    if (bgr == nullptr || pitch <= 0 || tile.w <= 0 || tile.h <= 0 || tile.x < 0 || tile.y < 0) {
        return out;
    }
    const std::size_t row_bytes = static_cast<std::size_t>(tile.w) * 3;
    out.resize(row_bytes * static_cast<std::size_t>(tile.h));
    for (int y = 0; y < tile.h; ++y) {
        const std::size_t src_off =
            static_cast<std::size_t>(tile.y + y) * static_cast<std::size_t>(pitch) +
            static_cast<std::size_t>(tile.x) * 3;
        const uint8_t* src = bgr + src_off;
        std::copy(src, src + row_bytes, out.begin() + static_cast<std::ptrdiff_t>(y * row_bytes));
    }
    return out;
}

// Translates mosaic-space points into tile-local coordinates by subtracting the tile origin.
// No clamping: points outside the tile keep negative or oversized coordinates.
inline std::vector<std::pair<int, int>> align_polygon_to_tile(
        const std::vector<std::pair<int, int>>& mosaic_poly, const AlignRect& tile) {
    std::vector<std::pair<int, int>> local;
    local.reserve(mosaic_poly.size());
    for (std::size_t i = 0; i < mosaic_poly.size(); ++i) {
        local.push_back(std::make_pair(mosaic_poly[i].first - tile.x, mosaic_poly[i].second - tile.y));
    }
    return local;
}

// ---- Polygon outline drawing (internal helpers) ----------------------------

// Sets one BGR pixel to solid red (0, 0, 255). The caller guarantees (x, y) is inside the image.
inline void align_set_red(std::vector<uint8_t>& bgr, int width, int x, int y) {
    const std::size_t i = (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                           static_cast<std::size_t>(x)) * 3;
    bgr[i] = 0;
    bgr[i + 1] = 0;
    bgr[i + 2] = 255;
}

// Stamps a square brush of side `thickness` centred on (x, y). Pixels outside the image are skipped.
// The loop bounds are intersected with the image, so huge thickness values stay cheap.
inline void align_stamp(std::vector<uint8_t>& bgr, int width, int height, int x, int y, int thickness) {
    const int lo = -(thickness / 2);
    const int hi = thickness - 1 - thickness / 2;
    const int dy_min = lo > -y ? lo : -y;
    const int dy_max = hi < (height - 1 - y) ? hi : (height - 1 - y);
    const int dx_min = lo > -x ? lo : -x;
    const int dx_max = hi < (width - 1 - x) ? hi : (width - 1 - x);
    for (int dy = dy_min; dy <= dy_max; ++dy) {
        for (int dx = dx_min; dx <= dx_max; ++dx) {
            align_set_red(bgr, width, x + dx, y + dy);
        }
    }
}

// Integer Bresenham walk between two points that are already inside the image.
inline void align_bresenham(std::vector<uint8_t>& bgr, int width, int height,
                            int x0, int y0, int x1, int y1, int thickness) {
    const int dx = (x1 > x0) ? (x1 - x0) : (x0 - x1);
    const int dy = -((y1 > y0) ? (y1 - y0) : (y0 - y1));
    const int sx = (x0 < x1) ? 1 : -1;
    const int sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        align_stamp(bgr, width, height, x0, y0, thickness);
        if (x0 == x1 && y0 == y1) {
            break;
        }
        const int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

// Rounds a clipped coordinate to the nearest pixel index in [0, max_index].
inline int align_round_clamp(double v, int max_index) {
    if (v <= 0.0) {
        return 0;
    }
    if (v >= static_cast<double>(max_index)) {
        return max_index;
    }
    return static_cast<int>(v + 0.5);
}

// Draws the segment (x0, y0)-(x1, y1), clipped to the image with Liang-Barsky.
// Parts outside the image are dropped; the visible part is drawn with a brush of `thickness`.
inline void align_draw_segment(std::vector<uint8_t>& bgr, int width, int height,
                               int x0, int y0, int x1, int y1, int thickness) {
    const double xmax = static_cast<double>(width - 1);
    const double ymax = static_cast<double>(height - 1);
    const double dx = static_cast<double>(x1) - static_cast<double>(x0);
    const double dy = static_cast<double>(y1) - static_cast<double>(y0);
    const double p[4] = {-dx, dx, -dy, dy};
    const double q[4] = {
        static_cast<double>(x0),
        xmax - static_cast<double>(x0),
        static_cast<double>(y0),
        ymax - static_cast<double>(y0)
    };

    double t0 = 0.0;
    double t1 = 1.0;
    for (int k = 0; k < 4; ++k) {
        if (p[k] == 0.0) {
            if (q[k] < 0.0) {
                return;  // parallel to this boundary and outside it
            }
            continue;
        }
        const double r = q[k] / p[k];
        if (p[k] < 0.0) {
            if (r > t1) {
                return;
            }
            if (r > t0) {
                t0 = r;
            }
        } else {
            if (r < t0) {
                return;
            }
            if (r < t1) {
                t1 = r;
            }
        }
    }

    const int cx0 = align_round_clamp(static_cast<double>(x0) + t0 * dx, width - 1);
    const int cy0 = align_round_clamp(static_cast<double>(y0) + t0 * dy, height - 1);
    const int cx1 = align_round_clamp(static_cast<double>(x0) + t1 * dx, width - 1);
    const int cy1 = align_round_clamp(static_cast<double>(y0) + t1 * dy, height - 1);
    align_bresenham(bgr, width, height, cx0, cy0, cx1, cy1, thickness);
}

// Draws the CLOSED polygon outline in solid red (BGR 0,0,255) on a tightly packed BGR buffer (pitch = width * 3).
// Segments are clipped to the image, so points far outside or negative never write out of bounds.
// Thickness below 1 is treated as 1. A buffer smaller than width * height * 3, or a non-positive size, is a no-op.
inline void align_draw_polygon(std::vector<uint8_t>& bgr, int width, int height,
                               const std::vector<std::pair<int, int>>& poly, int thickness) {
    if (width <= 0 || height <= 0 || poly.empty()) {
        return;
    }
    const std::size_t needed = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3;
    if (bgr.size() < needed) {
        return;
    }
    const int t = thickness < 1 ? 1 : thickness;
    const std::size_t n = poly.size();
    for (std::size_t i = 0; i < n; ++i) {
        const std::pair<int, int>& a = poly[i];
        const std::pair<int, int>& b = poly[(i + 1) % n];
        align_draw_segment(bgr, width, height, a.first, a.second, b.first, b.second, t);
    }
}

// ---- Capture progress ------------------------------------------------------

// Tracks which expected column channels (camera indices) have been finished in align mode.
// A channel is finished once its tile and Azure images were written (or it was skipped with a warning).
// Indices that are not expected are ignored. With no expected channels, complete() is true at once;
// the caller decides what to do in that case.
class AlignProgress {
public:
    AlignProgress() {}

    explicit AlignProgress(const std::vector<int>& expected) : expected_(expected) {}

    std::size_t expected_count() const { return expected_.size(); }

    std::size_t finished_count() const {
        std::size_t n = 0;
        for (std::size_t i = 0; i < expected_.size(); ++i) {
            if (is_finished(expected_[i])) {
                ++n;
            }
        }
        return n;
    }

    bool is_finished(int index) const {
        return std::find(finished_.begin(), finished_.end(), index) != finished_.end();
    }

    // Marks an expected channel as finished. Repeated calls and unexpected indices have no effect.
    void finish(int index) {
        if (!expects(index) || is_finished(index)) {
            return;
        }
        finished_.push_back(index);
    }

    // True when every expected channel is finished.
    bool complete() const { return finished_count() == expected_.size(); }

    // Expected channels that are not finished yet, in the order they were expected.
    std::vector<int> pending() const {
        std::vector<int> out;
        for (std::size_t i = 0; i < expected_.size(); ++i) {
            if (!is_finished(expected_[i])) {
                out.push_back(expected_[i]);
            }
        }
        return out;
    }

private:
    bool expects(int index) const {
        return std::find(expected_.begin(), expected_.end(), index) != expected_.end();
    }

    std::vector<int> expected_;
    std::vector<int> finished_;
};

// ---- Fixed capture file names ----------------------------------------------

// Joins a directory and a file name with exactly one '/' between them.
// An empty directory yields the bare file name.
inline std::string align_join_path(const std::string& dir, const std::string& file_name) {
    if (dir.empty()) {
        return file_name;
    }
    if (dir[dir.size() - 1] == '/') {
        return dir + file_name;
    }
    return dir + "/" + file_name;
}

// Fixed per-camera tile image name. Reusing the name overwrites the previous capture.
inline std::string align_tile_path(const std::string& dir, int cam_id) {
    return align_join_path(dir, "cam_" + std::to_string(cam_id) + "_tile_roi.jpg");
}

// Fixed per-camera Azure image name. Reusing the name overwrites the previous capture.
inline std::string align_azure_path(const std::string& dir, int cam_id) {
    return align_join_path(dir, "cam_" + std::to_string(cam_id) + "_azure.jpg");
}

// Fixed full-mosaic image name, with every column ROI drawn on it. Reusing the name overwrites the previous capture.
inline std::string align_mosaic_path(const std::string& dir) {
    return align_join_path(dir, "mosaic_roi.jpg");
}

#endif // ALIGN_CAPTURE_HPP
