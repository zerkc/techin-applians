# Feature: column ROI scale to mosaic space

## Objective
The column ROI used by the probe (detector + Azure crop) must land on the same area nvdsanalytics draws, in every tile.

## Problem
Evidence from the first `make test-align` run (align/*.jpg, 2 cameras, ANALYTICS_VERSION=v2):
- Probe polygon (red) = raw `roi-columna` numbers used as mosaic coordinates (cam0 x 405..715, cam1 x 1200..1500).
- nvdsanalytics polygon (yellow, `columna=0`) = the same numbers read as a per-camera 1920x1080 space (`config-width/height`), scaled into the 960x1080 tile: x halved, y unchanged, plus the tile origin (cam1 tile x starts at 960 -> ~1560..1710 in mosaic).
- Yellow sits on the real column in both cameras; red does not. Azure crops (cam_557_azure.jpg, cam_558_azure.jpg) do not show the column.

## Why
The obstruction detector and the Azure photos analyze/show the wrong area, so codes 5/6 (and the buzzer) do not reflect the real column.

## Authorized scope
- New pure header `src/roi_mapping.hpp` + `tests/test_roi_mapping.cpp`.
- Apply the conversion where column channels are built from `g_column_rois` (src/probes.hpp, src/main.cpp if needed).
- Fix the README "Known limitations" note that says coordinates are in mosaic space.
- Out of scope: nvdsanalytics config values, PPE logic, tiler layout, Azure event names.

## Constraints
- Mapping: `x_mosaic = tile.x + x * tile.w / config_w`, `y_mosaic = tile.y + y * tile.h / config_h`, config_w/h = 1920/1080 (nvdsanalytics `config-width/height`), tile from `align_tile_rect(index, rows, cols, 1920, 1080)` with `envcfg::tiler_grid(camera_count)`.
- Applied once, in one place, so detector, Azure crop and ALIGN drawing share the same polygon.
- Only v2 verified by images; v1 untested.
- English artifacts. Branch feat/parametrize-versions. Conventional commits, no Co-Authored-By. No push without confirmation.

## Tasks
- [x] R1 Feature doc + Engram mirror (inline; mirror id 4557)
- [x] R2 (host test + ASan/UBSan green) `src/roi_mapping.hpp` + `tests/test_roi_mapping.cpp` (delegated: implement)
- [x] R3 (probes.hpp read-reviewed only, not compiled on macOS) Apply mapping in probes/main + README fix (delegated: implement)
- [ ] R4 Verify host tests; the user regenerates the samples with `make test-align` on the Jetson (user-owned, pending)

## Acceptance criteria
- Host test covers cam0/cam1 of the 1x2 grid with the v2 polygons: cam0 405->202/203, cam1 1200->1560, y unchanged.
- After the fix, in align/*_tile_roi.jpg the red polygon overlaps the yellow one.

## Verification
- `g++ -std=c++11 -Wall -Wextra -pthread -o build/test_roi_mapping tests/test_roi_mapping.cpp && ./build/test_roi_mapping`
- `g++ -std=c++11 -Wall -Wextra -pthread -o build/test_align_capture tests/test_align_capture.cpp && ./build/test_align_capture`
- Hardware (pending): `make test-align` on the Jetson.

## Route per task
Delegated (2+ files, tests, >20 lines).

## Commits
R2+R3: see `git log` (fix(column): scale roi-columna into the camera tile).

## Next step
The user rebuilds and runs `make test-align` on the Jetson and compares red vs yellow in align/*_tile_roi.jpg.
