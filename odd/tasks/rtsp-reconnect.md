# Feature: RTSP bus logging and per-camera reconnection

## Objective
When a camera stream fails or stalls, the app logs why (which camera, which element, which message) and reconnects that
camera by itself. If nothing recovers for a long time, the app exits with a non-zero code so a supervisor restarts it.

## Problem
Observed on the Jetson: `nvstreammux: Successfully handled EOS for source_id=0/1/2`, then the app stayed alive doing nothing.
src/main.cpp has no GStreamer bus watch (only `g_main_loop_run`, ~line 378), so errors/EOS are never logged and never acted on.

## Why
A zombie process looks healthy from outside: no events, no Azure, no buzzer, and a supervisor never restarts it.

## Authorized scope
- Pure watchdog logic (new header + host tests), env parsing, docs.
- src/main.cpp: bus watch + logs, frame-arrival probe per camera, per-camera branch restart, give-up exit.
- Out of scope: tracker ID instability, buzzer, event rules, Azure.

## Constraints
- src/ code must stay -std=c++11 compatible; tests use c++17.
- GStreamer/DeepStream are NOT installed on the dev Mac: src/main.cpp cannot be compiled or run here. Runtime behavior is verified only on the Jetson.
- One shared pipeline, one rtspsrc -> rtph265depay -> h265parse -> nvv4l2decoder chain per camera, each decoder on its own nvstreammux pad sink_<i> (main.cpp ~270-330).
- New env vars follow the existing envcfg pattern and fail fast on invalid values.

## Design
- `CameraWatchdog` (pure, injected clock in ms): per camera last-frame time, restart count, backoff. Decides per tick: OK / RESTART(camera) / GIVE_UP.
  - RESTART when a camera had no frame for RTSP_STALL_SECONDS (default 15), with backoff between restarts of the same camera.
  - GIVE_UP when no camera produced a frame for RTSP_GIVEUP_SECONDS (default 300; 0 disables).
- main.cpp: frame probe on each decoder src pad updates last-frame; bus watch logs ERROR/WARNING/EOS with the camera and element;
  an ERROR/EOS from a camera branch or a stall triggers a branch restart (branch to NULL, flush-stop on the mux pad, back to PLAYING);
  GIVE_UP quits the loop and main returns a non-zero code.

## Tasks
- [x] T1 (delegated: new header + tests + env + docs) Pure CameraWatchdog + env parsing (RTSP_STALL_SECONDS, RTSP_GIVEUP_SECONDS) + host tests.
- [x] T2 (implemented, device validation PENDING; main.cpp not compilable on host) Bus watch + logs, frame probes, branch restart, give-up exit.

## Acceptance criteria
- Host tests pass for the watchdog and the env parsing.
- Read-through confirms: every bus ERROR/WARNING/EOS is logged with camera + element + message; stall and ERROR/EOS restart only the affected camera; exit code is non-zero on give-up.
- On the Jetson (pending): unplug/replug a camera, see the log, and see frames resume without restarting the app.

## Verification
- `g++ -std=c++17 -Wall -Wextra -o /tmp/test_camera_watchdog tests/test_camera_watchdog.cpp && /tmp/test_camera_watchdog`
- `g++ -std=c++17 -Wall -Wextra -o /tmp/test_env_config tests/test_env_config.cpp && /tmp/test_env_config`
- On device: `make refined` and a camera disconnect test.

## Next step
Build on the Jetson (make refined) and run the on-device checks in the T2 report.
