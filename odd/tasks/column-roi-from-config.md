# Feature: column-roi-from-config

## Objective
The column ROI polygons used by the probe (photo crop sent to Azure) and by the NCC detector come from the active nvdsanalytics config (`analytics/<ANALYTICS_VERSION>/config_nvdsanalytics.txt`, key `roi-columna` under `[roi-filtering-stream-N]`), not from hardcoded values.

## Problem (verified by reading code and the photos in events/)
- `src/probes.hpp:62-68` `canales_columna()` hardcodes polygons per Jetson. Jetson02 values (405,380... / 1300,200...) are the OLD ones, commented out in `analytics/v2/config_nvdsanalytics.txt`. Active v2 polygons: stream 0 = 405;520;585;410;715;475;515;600, stream 1 = 1200;300;1300;235;1500;295;1410;385. Commit 68e9da5 changed only the config. Result: the JPEG sent to Azure crops the wrong area (`events/columna_557.jpg`, `columna_558.jpg` show the overlay polygon cut at the bottom).
- `src/analitica_columna.hpp:54-55` `ROI_CAM0/1` are Jetson01 polygons used on every host (`:137`, `:158`). On Jetson02 the sampling bbox does not overlap that polygon, so no sample is valid and the column is never flagged.

## Authorized scope
Read polygons from the analytics config text; pass them to the detector and to the crop. Tests. No push.

## Constraints
- App builds with `-std=c++11` (Makefile default): no C++14/17 in src headers, no brace-init of structs with default member initializers.
- `main.cpp`, `probes.hpp`, `epp_processor.hpp` compile only in the Jetson container: say so, do not claim they compile.
- Detector API stays backward compatible (optional polygon argument, default = old ROI_CAM0/1) so existing tests and `tools/probar_columna_clips.cpp` keep working.
- Per-channel state in the detector stays keyed by camera index 0/1.

## Design
- Pure parser `roi_columna_polygons(config_text)` -> map stream id -> vector of points. Reads only active (non-comment) `roi-columna=` lines inside `[roi-filtering-stream-N]` sections; ignores other sections; ignores polygons with < 3 points, odd coordinate count, or zero area (v1 has `0;0;0;0;0;0;0;0` for a stream).
- main.cpp parses `analytics_original` once and hands the result to probes (a setter like `set_column_rois(...)`).
- probes.hpp builds `CanalColumna` from those polygons for stream ids 0 and 1 (and < CAMERA_COUNT). A stream without a valid polygon skips the column check and logs one `[CONFIG]` line. Telemetry camera id / label logic unchanged.
- Log at startup the polygons used per channel.

## Tasks
- [x] T1 Pure parser + tests (RED then GREEN). Observed: RED = compile error `no member named 'roi_columna_polygons'`; GREEN = `test_env_config: all tests passed` (c++17, no warnings).
- [x] T2 Detector accepts optional polygon (default old ROI_CAM0/1) + tests for a non-default polygon. Observed: RED = `no matching function for call to 'calcular_cambio_base_columna'`; GREEN = 99 checks, 0 failed under c++17 and c++11 (82 original + 17 new).
- [x] T3 Wire main.cpp and probes.hpp, remove hardcoded `canales_columna` values, startup log, README note. Host read-through and syntax-only check of the extracted probe block (c++11 and c++17). Not compiled: main.cpp and probes.hpp need the Jetson DeepStream container. Jetson compile still pending.

## Acceptance criteria
- Parser tests: active line read; commented lines ignored; wrong section ignored; degenerate/zero polygons ignored; v2 file content yields the two polygons listed above; v1 stream 2 (all zeros) yields none.
- Detector test: a polygon far from the old ROI_CAM0 (e.g. the Jetson02 v2 polygon) detects a changed block pattern.
- All host tests green under c++17; header syntax OK under `-std=c++11`.
- Jetson compile and a real event photo check pending.

## Verification
- `g++ -std=c++17 -Wall -Wextra -pthread tests/test_*.cpp` (each) and c++11 `-fsyntax-only` on headers.

## Next step
Delegate T1-T3 to `implement`.
