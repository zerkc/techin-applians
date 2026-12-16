# Feature: bench-fps

## Objective
`make bench` runs the real RTSP pipeline with Azure sending disabled and prints live per-camera FPS (input vs processed) once per second, plus average probe time.

## Problem
No FPS counter exists. The perf plan (odd/tasks/perf-optimization-plan.md, on branch chore/cleanup-and-readme) needs a measured baseline (P4.1) before any optimization.

## Authorized scope
- `src/fps_meter.hpp` (new, pure, host-testable), `tests/test_fps_meter.cpp` (new), `src/main.cpp`, `src/probes.hpp` (probe timing only), `Makefile` (new `bench` target), `README.md`.
- Branch: `feat/parametrize-versions`. No push.

## Design (agreed with user)
- Per camera, one log line per second: `[BENCH] cam1 in=25.0 out=24.8 | cam2 in=25.0 out=14.2 WARN | probe_ms=11.2`.
- `in`: buffers per second from each decoder src pad (before the streammux).
- `out`: frames per `frame_meta->source_id` counted BEFORE the tiler (analytics src pad); source_id after the tiler is unreliable (see probes.hpp heuristic at the camera_index line).
- `probe_ms`: average duration of `analytics_src_pad_buffer_probe` (final pad).
- `BENCH=1` (real env > .env) skips AzureIoTManager::configure and logs one line. Do NOT blank Azure vars: empty env falls through to .env.
- Report from a GLib 1 s timeout on the main loop; counters are touched from several streaming threads (thread-safe).
- Optional `tegrastats` via `make bench TEGRASTATS=1`.

## Tasks
- [x] T1 FpsMeter pure header + host test (RED first) — RED: missing header; GREEN: all host asserts pass
- [x] T2 Wire probes + BENCH mode in main.cpp — compile NOT verifiable on macOS; diff re-read only
- [x] T3 make bench + README — `make -n bench` dry run OK; target builds `bin/techint_app_refined` (no `app` target exists)
- [x] T4 Verify + work-unit commit (host tests green, make -n bench ok)

## Acceptance
- Host test covers rates, per-camera independence, WARN rule, reset between windows, zero-input edge.
- `make -n bench` shows the BENCH=1 run.
- main.cpp not compilable on macOS: reported as not verifiable, to be built in the Jetson container.

## Verification
- `g++ -std=c++17 -Wall -Wextra -o /tmp/test_fps_meter tests/test_fps_meter.cpp && /tmp/test_fps_meter`
- existing tests still pass; `make -n bench`.

## Next step
Delegate to `implement`; then first real run on the Jetson (baseline for P4.1).
