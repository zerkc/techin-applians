# Feature: bench-nobgr (experiment)

## Objective
`make bench-nobgr` runs the pipeline WITHOUT tiler, OSD and BGR conversion, to measure how much the per-frame BGR/mosaic path costs and whether the periodic FPS dips (in drops to 10-15 on both cameras every 4-5 s) disappear.

## Why
Baseline (make bench) shows probe_ms ~0.0 and periodic simultaneous dips. BGR is only used for the column check (every 10 s, probes.hpp ~134) and event evidence crops, yet tiler + nvdsosd + nvvideoconvert(BGR) run every frame. The experiment decides whether P4 (remove BGR) is justified before rewriting the column check.

## Authorized scope
- `src/main.cpp`, `Makefile`, `README.md`, this file. Branch `feat/parametrize-versions`. No push.

## Design
- `BENCH_NOBGR=1` (real env > .env, same Config as BENCH) implies bench mode (Azure disabled, per-camera in/out FPS). Without BENCH it still forces bench.
- In this mode: do NOT add/link tiler, osd, nvvidconv, capsfilter; link `... analytics -> sink (fakesink)`. Unused elements must be unref'd (not leaked, not left unlinked in the bin).
- Do NOT attach the final detection probe (needs BGR). Keep bench_decoder_probe (in) and bench_analytics_probe (out). probe_ms will read 0.0: document it.
- Print one banner: `[BENCH] NOBGR experiment: no tiler/OSD/BGR, detection rules and column check are OFF (measures raw pipeline throughput)`.
- Normal and plain-bench behavior must be unchanged.
- Makefile: `bench-nobgr` target (+ .PHONY + help), runs `BENCH=1 BENCH_NOBGR=1 ./bin/techint_app_refined` (same binary rule as `bench`).
- README: short note in the Benchmark section on how to compare `make bench` vs `make bench-nobgr` (average in/out over >=60 s, count of WARN lines), and that results are experimental (detections off).

## Tasks
- [x] T1 main.cpp NOBGR pipeline path + banner
- [x] T2 Makefile target + README
- [x] T3 Verify + work-unit commit (host tests green, make -n ok, diff reviewed)

## TDD exception
Pure GStreamer wiring; no deterministic host-runnable test exists (main.cpp not compilable on macOS). Verified by `make -n` and careful diff reading; real validation on the Jetson.

## Acceptance
- `make -n bench-nobgr` shows BENCH_NOBGR=1 run; existing 4 host tests still pass.
- Diff shows no change to the non-NOBGR path.
