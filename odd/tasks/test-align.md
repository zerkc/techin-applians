# Feature: make test-align

## Objective
`make test-align` captures, per column camera, two images into a committable folder so the ROI/crop deviation can be validated and adjusted:
1. The camera's tile of the mosaic (its half) with the column ROI polygon drawn on it.
2. The exact JPEG that would be sent to Azure for that camera (bounding box of the ROI).

Addition (user request): also save the FULL mosaic with every column ROI drawn, as one shared file `align/mosaic_roi.jpg` (not per camera, so the cap of 2 images per camera still holds). Reason: the mosaic itself may or may not be the cause of the misalignment, so keep it visible.

## Problem
Column images reach Azure misaligned. Hypothesis (not hardware-verified): the same `roi-columna` polygon is read by nvdsanalytics before the tiler (per-camera 1920x1080 space, `src/main.cpp:324`) and by the column probe after the tiler (mosaic space, `src/probes.hpp:104-111`). With 2 cameras the tiler is 1 row x 2 cols (`src/env_config.hpp:205-210`), so each tile is 960x1080.

## Why
Give a repeatable visual check so ROI coordinates can be tuned and verified, with git history of the last capture.

## Authorized scope
- New `src/align_capture.hpp` (pure helpers) and `tests/test_align_capture.cpp`.
- Hook in `src/probes.hpp` (align mode only).
- `Makefile` target `test-align`, README section, new `align/` folder.
- Out of scope: changing ROI coordinates, tiler layout, nvdsanalytics config, the Azure event names, and any default (non-align) behavior.

## Constraints
- Align mode is opt-in (env var set only by `make test-align`); default runtime behavior unchanged.
- In align mode: no Azure send, no cooldown gate, no buzzer; capture once per column camera, then exit cleanly.
- Fixed filenames per camera so files are overwritten: at most 2 images per camera in git.
- Probe buffer is mapped read-only: draw on a copy of the tile.
- Output goes to a repo-relative dir (`align/`), not `/workspace/techint_epp/events`.
- English for code/comments/docs.
- Branch: `feat/parametrize-versions`. Conventional commits, no Co-Authored-By. No push/PR without confirmation.

## Tasks
- [x] T1 Feature doc + Engram mirror (inline; mirror id 4555)
- [x] T2 (host test green, ASan/UBSan clean; also has `align_mosaic_path`) `src/align_capture.hpp` pure helpers (tile rect from index/rows/cols, polygon outline draw on BGR copy, fixed file names) + `tests/test_align_capture.cpp` (delegated: implement, multi-file + tests)
- [x] T3 (host test green + ASan clean; GStreamer glue read-reviewed only, not compiled on macOS; adds AlignProgress, PPE skipped in align mode, ALIGN_DIR resolves against APP_ROOT unless absolute) Align hook in `src/probes.hpp` + env wiring in `src/main.cpp` (delegated: implement)
- [x] T4 (make -n expands correctly, nothing ignored in align/) `Makefile` target `test-align`, README section, `align/.gitkeep` (delegated: implement)
- [x] T5 (host test + ASan/UBSan + make -n observed green; hardware run still PENDING on the Jetson) Verify: host tests + syntax/build check available on macOS; hardware run pending on Jetson (delegated: verify)

## Acceptance criteria
- Host test for tile rect / polygon draw / file names passes.
- `make test-align` on the Jetson writes `align/cam_<id>_tile_roi.jpg` and `align/cam_<id>_azure.jpg` per column camera, overwriting on rerun, and the process exits by itself.
- Default `make run` path unchanged (no new output, no new gating).

## Verification
- `g++ -std=c++11 -Wall -Wextra -pthread -o build/test_align_capture tests/test_align_capture.cpp && ./build/test_align_capture`
- Hardware: `make test-align` on the Jetson (pending, cannot run here).

## Route per task
All code tasks `delegated` (trigger: 2+ files, tests required, >20 lines; map estimate 120-250 lines).

## Commits
None yet.

## Next step
Run `make test-align` on the Jetson (CAMERA_COUNT=2), check the 5 files and that the process exits by itself, then commit `align/`.
