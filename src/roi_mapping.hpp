#ifndef ROI_MAPPING_HPP
#define ROI_MAPPING_HPP

// Pure mapping of column ROI polygons from per-camera config space into mosaic space.
// Header-only and dependency-free: no GStreamer, libjpeg, curl or OpenCV.
//
// nvdsanalytics reads roi-columna in a per-camera space of config-width x config-height (1920x1080).
// The tiler scales each camera into its tile of the mosaic, so the same polygon must be scaled into
// that tile before it is used for the detector, the Azure crop or the ALIGN drawing:
//
//   x_mosaic = tile.x + x * tile.w / config_w
//   y_mosaic = tile.y + y * tile.h / config_h
//
// The tile comes from envcfg::tiler_grid(camera_count) and align_tile_rect(index, rows, cols, mosaic_w, mosaic_h).
// Each division rounds to the nearest integer, ties away from zero (202.5 -> 203). Math is 64-bit.

#include <climits>
#include <cstddef>
#include <utility>
#include <vector>
#include "align_capture.hpp"
#include "env_config.hpp"

// num / den rounded to the nearest integer, ties away from zero. `den` must be positive.
inline long long roi_div_round(long long num, long long den) {
    const bool negative = num < 0;
    const long long magnitude = negative ? -num : num;
    long long q = magnitude / den;
    const long long r = magnitude % den;
    if (2 * r >= den) {
        ++q;
    }
    return negative ? -q : q;
}

// Maps a polygon given in config space of camera `index` into mosaic space.
// Returns an empty vector for invalid input: an empty polygon, index outside [0, camera_count),
// non-positive config or mosaic size, a tile that is empty, or a mapped value outside the int range.
// Points outside the config area are not clamped: they map outside the camera's tile.
inline std::vector<std::pair<int, int>> roi_config_to_mosaic(
        const std::vector<std::pair<int, int>>& poly, int index, int camera_count,
        int mosaic_w, int mosaic_h, int config_w = 1920, int config_h = 1080) {
    std::vector<std::pair<int, int>> out;
    if (poly.empty() || camera_count < 1 || index < 0 || index >= camera_count ||
        config_w <= 0 || config_h <= 0) {
        return out;
    }
    int rows = 1;
    int cols = 1;
    envcfg::tiler_grid(camera_count, rows, cols);
    const AlignRect tile = align_tile_rect(index, rows, cols, mosaic_w, mosaic_h);
    if (tile.w <= 0 || tile.h <= 0) {
        return out;
    }

    out.reserve(poly.size());
    for (std::size_t i = 0; i < poly.size(); ++i) {
        const long long x = roi_div_round(static_cast<long long>(poly[i].first) * tile.w, config_w) + tile.x;
        const long long y = roi_div_round(static_cast<long long>(poly[i].second) * tile.h, config_h) + tile.y;
        if (x < INT_MIN || x > INT_MAX || y < INT_MIN || y > INT_MAX) {
            out.clear();
            return out;
        }
        out.push_back(std::make_pair(static_cast<int>(x), static_cast<int>(y)));
    }
    return out;
}

#endif // ROI_MAPPING_HPP
