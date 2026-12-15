# Feature: parametrize-versions

## Objective
Models and analytics from both Jetsons coexist in versioned folders (v1 = master adf05e4, v2 = Jetson 2 snapshot 74172c5), selectable via .env / environment variables. Camera count and URLs configurable too.

## Problem
Paths, camera URLs and camera count are hardcoded (src/main.cpp:49-75, configs/config_infer_*.txt absolute paths).

## Authorized scope
Branch feat/parametrize-versions (from snapshot/jetson2-rsync). No push/PR without confirmation.

## Constraints / decisions
- Env vars override .env. English artifacts.
- CAMERA_COUNT may exceed the number of ROI groups: cameras without ROI keep PPE detection and skip analytics (user decision).
- Credentials must not be committed: .env gitignored, .env.example with placeholders.

## Tasks
- [x] T1 versioned layout (delegated) - ff34c07
- [x] T2 env_config.hpp loader + host test passing (delegated) - 30b5cc7
- [x] T3 version selection in main.cpp (delegated) - 82ee13b. UNVERIFIED: not compiled, needs Jetson build
- [x] T4 camera count/URLs, no-ROI cameras (delegated) - 82ee13b. UNVERIFIED: not compiled, needs Jetson build
- [x] T5 .env.example, .gitignore, README (delegated) - 1214ee1

## Acceptance
App reads config from .env/env; changing MODEL_VERSION/ANALYTICS_VERSION/CAMERA_* needs no recompile or file edits.

## Verification
Host-compilable unit test for env_config.hpp; DeepStream build only possible on Jetson (pending).

## Next step
Build on Jetson (DeepStream). Open decisions: models/v2/config_infer_mangas.txt:16 custom-lib (cascos vs vest .so); v1 vs v2 parser differences; column ROIs vs CAMERA_COUNT>2; rotate RTSP credentials in git history.
