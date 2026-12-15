# Performance optimization plan (FUTURE, not started)

Status: planned. No source changes authorized yet.
Origin: Jetson performs worse than Colab; pipeline mapped on 2026-12-15. All items are HYPOTHESES until measured.

## Objective
Raise FPS / lower latency of the DeepStream C++ PPE pipeline on Jetson without leaving C++.

## Priority tasks (main focus: P4 and P5)

### P4 - Remove unconditional BGR/CPU conversion (main)
Problem: tiler 1920x1080 + nvdsosd + nvvideoconvert to BGR capsfilter feeds a `fakesink`; probe maps the BGR GstBuffer on CPU every frame (`src/main.cpp:83-110`, `src/probes.hpp:25-32`).
Plan:
- P4.1 Measure baseline first (FPS probe + `tegrastats`), record numbers here.
- P4.2 Drop nvdsosd and BGR capsfilter from the hot path; keep NV12/RGBA in NVMM memory.
- P4.3 Convert/copy a frame to BGR only when an event fires (use NvBufSurface map/transform for that single frame, per-source crop).
- P4.4 Fix the stride assumption (pitch 5760 hardcoded) by reading the real pitch from the surface.
- P4.5 Re-measure and compare against P4.1.
Acceptance: no per-frame CPU image mapping; evidence images still saved correctly on events; FPS delta documented.
Risk: per-source coordinate alignment (tiled output vs per-frame object metadata) must be validated.

### P5 - Make the probe O(n) and cheap (main)
Problem: evaluator is called once per object and rescans all objects/accessories (O(n^2)), and logs even when cooldown blocks sending (`src/probes.hpp:60-65`, `src/epp_processor.hpp:42-43,69-70,91-108`).
Plan:
- P5.1 Add a deterministic unit test for helmet/person matching (RED first).
- P5.2 Evaluate once per frame/source: collect persons and accessories one time, then match.
- P5.3 Check cooldown before logging/matching; reduce log verbosity in the hot path.
- P5.4 Keep a per-frame time measurement (probe duration) to prove the gain.
Acceptance: single pass per frame, same detections as before on a recorded clip, probe time reduced.

## Backlog (from the same analysis)
- B1 Move curl/JPEG/disk/base64 out of the streaming thread (worker thread + bounded queue). Likely highest impact; do before P4/P5 if measuring confirms stalls (`src/epp_processor.hpp:110-131`, `src/azure_iot_manager.hpp:123-127`).
- B2 Verify helmet/vest `process-mode=1` vs intended `2` (secondary on person crops); test infer on person crops only.
- B3 Align batch sizes (mux 2 vs nvinfer 1) and rebuild engines with batch 2.
- B4 Try `interval` 1-2 on the primary detector with the tracker filling gaps.

## Constraints
- Stay in C++ / DeepStream.
- Measure before and after every task; no claims without observed output.

## Verification (to define per task)
- FPS probe + `tegrastats` on the Jetson, same input clip, before/after.

## Next step
Take baseline measurements (P4.1), then decide whether B1 goes first.
