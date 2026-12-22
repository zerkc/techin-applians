# techint_epp

DeepStream application for PPE detection (helmets, sleeves, persons) on Jetson, with
per-camera RTSP sources, optional ROI analytics, and Azure IoT telemetry.

## Configuration

All deployment settings come from environment variables or a `.env` file. Nothing needs to be
recompiled or edited in the configs to change model version, analytics set, or cameras.

### Layout

```
models/v1/      model set 1 (Jetson 1, master): ONNX, TensorRT engines, labels, config_infer_*.txt
models/v2/      model set 2 (Jetson 2): same file set
analytics/v1/   nvdsanalytics config set 1 (config_nvdsanalytics.txt)
analytics/v2/   nvdsanalytics config set 2
custom/         custom inference libraries (shared by both model sets)
modelos/        symlink to models/v2, kept so the older flat paths still resolve
configs/        tracker, DeepStream app and other configs (not version-specific)
```

The versioned `config_infer_*.txt` files use the placeholder `@APP_ROOT@` instead of absolute
paths. At startup the application copies them to `/tmp/techint_cfg_<pid>/`, replaces the
placeholder with `APP_ROOT`, and removes the copies on exit. The `nvdsanalytics` config is
handled the same way.

### Variables

| Variable | Default | Meaning |
|---|---|---|
| `APP_ROOT` | `/workspace/techint_epp` | Deployment root that contains `models/`, `analytics/`, `custom/`. |
| `MODEL_VERSION` | `v2` | Folder under `models/` used for PGIE and SGIE configs. |
| `ANALYTICS_VERSION` | `v2` | Folder under `analytics/` used for `nvdsanalytics`. |
| `CAMERA_COUNT` | `2` | Number of cameras. Must be at least 1. |
| `CAMERA_<n>_URL` | none | RTSP URL of camera `n`, for `n` from 1 to `CAMERA_COUNT`. Required. |
| `ALERT_COOLDOWN_SECONDS` | `180` | Alert cooldown in seconds, integer 0 or more. `0` disables it. |
| `RTSP_STALL_SECONDS` | `15` | Seconds without a frame before a camera is restarted on its own, integer 1 or more. Restarts back off exponentially per camera, capped at 8x. |
| `RTSP_GIVEUP_SECONDS` | `300` | Seconds with no frame from any camera before the app exits with a non-zero code, integer 0 or more. `0` disables it. |
| `DEBUG` | `false` | `1` logs the `[REGLA COMPILADA]` line of compliant events (codes 20 and 21). They are never sent to Azure or the buzzer, with or without it. |
| `BUZZER_ENABLED` | `0` | `1` enables the Arduino Nano buzzer. Off: no serial port is opened and no thread starts. |
| `BUZZER_DEVICE` | `/dev/ttyUSB0` | Serial port of the Nano (9600 8N1). Used only when `BUZZER_ENABLED=1`. |
| `BUZZER_REPEAT_SECONDS` | `5` | While a helmet (10) or short-sleeves (11) infraction keeps being detected, the buzzer repeats at this interval, integer 2 or more. Independent of `ALERT_COOLDOWN_SECONDS`, which still controls Azure. |
| `ENV_FILE` | `./.env` | Path of the `.env` file to read. |

`ALERT_COOLDOWN_SECONDS` sets how long the same camera, tracker (person or column) and event code stay blocked after an alert: a repeat inside that window writes no snapshot and sends nothing, while a different event code, tracker or camera is not affected.

`BUZZER_ENABLED=1` makes the application write one byte to the Nano for each alert that passes the cooldown: no helmet (code 10) writes `1`, short sleeves (11) writes `2`, column obstructed (5) writes `3`. Other codes stay silent. The port is tried at startup and then opened lazily when a notification is due, not polled while idle. The first write after every open waits 2 s, because the Nano resets when the port opens. A failed open or write counts as a failed attempt; after a failed write the port is reopened on the next attempt. A notification gets at most 3 attempts and is dropped after 5 s, so it is never retried forever. A worker thread does the writes, so the camera pipeline never blocks on serial I/O. Serial output is Linux-only; elsewhere the buzzer logs one line and stays off.

To check it on a Jetson with the Nano plugged in, set `BUZZER_ENABLED=1` and run `make test-buzzer`. It runs the unit tests, then `tools/probar_buzzer.cpp`: port access, a dead-letter check against a missing port (needs no hardware), silent codes, and the three sounds (listen for 3 different patterns). Exit code 0 means the automatic checks passed; the sound itself is a manual check.

`RTSP_STALL_SECONDS` and `RTSP_GIVEUP_SECONDS` control camera recovery (not active in `ALIGN_MODE`). Every GStreamer bus `ERROR`, `WARNING` and `EOS` is logged as a `[RTSP]` line with the camera (`cam=<n>`, 1-based, or `unknown` when the element is not a camera branch) and the element name; RTSP URLs are replaced by `<rtsp-url>` in these lines. A camera with no frame for `RTSP_STALL_SECONDS` (default 15), or one that reports an `ERROR`, gets only its own branch (`src`, `depay`, `parse`, `dec`) set to NULL and back to PLAYING; the other cameras keep running. An `ERROR` restarts a camera only if it was not restarted within the last stall window, and repeated stall restarts of the same camera wait longer each time, up to 8 times the stall window. If no camera produces a frame for `RTSP_GIVEUP_SECONDS` (default 300, `0` disables it), the application logs the reason and exits with code 2, so a supervisor can restart it.

A missing `CAMERA_<n>_URL` stops the application at startup with an error that names the variable.
An invalid `CAMERA_COUNT`, an invalid `ALERT_COOLDOWN_SECONDS` (negative or not an integer) or an unknown value for a boolean setting also stops it with an error.
The application never prints RTSP URLs because they contain credentials.

### Precedence and `.env` format

1. A real environment variable wins over `.env`. Empty values count as unset.
2. `.env` wins over the built-in default.
3. A missing `.env` file is not an error. The startup log says so.

`.env` syntax: one `KEY=VALUE` per line. Blank lines and lines starting with `#` are ignored.
Surrounding whitespace is trimmed. Values may be wrapped in `'` or `"` quotes. Unquoted values end
at an inline comment (`#` preceded by a space or tab), so `abc#def` stays intact.

Copy `.env.example` to `.env` and fill in your values. `.env` is gitignored.

### Cameras and ROI

- Camera `n` (1-based) is source index `n-1` in the pipeline. Its nvdsanalytics group is
  `[roi-filtering-stream-(n-1)]`.
- The number of ROI groups is read from the selected analytics config at startup, and the log
  reports it.
- A camera without a group in that config still runs PPE detection (helmets, sleeves). The
  application adds a no-ROI group for it in the generated copy: a zero polygon with `enable=1`
  and `class-id=0`. The polygon matches nothing, so no ROI events are produced.
- The column check (the 10-second `COLUMNA` probe) runs only for cameras 0 and 1. Other cameras skip it.
- The column polygon for cameras 0 and 1 is the `roi-columna=` line in their `[roi-filtering-stream-N]`
  group of the active analytics config. The same polygon drives the detector and the JPEG crop sent
  to Azure. Commented lines, other sections, and polygons with fewer than 3 points, an odd number of
  coordinates, non-numeric values or zero area are ignored. A camera without a valid polygon skips the
  column check and the startup log says so. Startup logs the polygon used for each column channel.
- Telemetry camera ids are `557 + (n-1)`: camera 1 is 557 and camera 2 is 558, as before.
- The tiler grid is `cols = ceil(sqrt(CAMERA_COUNT))`, `rows = ceil(CAMERA_COUNT / cols)`. Two cameras
  give 1x2, the layout used so far. The output stays 1920x1080.

### Azure IoT Hub (optional)

Telemetry is sent to Azure IoT Hub only when all three variables are set to non-empty values:

| Variable | Meaning |
|---|---|
| `AZURE_IOTHUB_HOSTNAME` | Host name of the IoT Hub, for example `YOUR-HUB.azure-devices.net`. |
| `AZURE_DEVICE_ID` | Device identity registered in the hub. |
| `AZURE_DEVICE_KEY` | Base64 primary or secondary key of that device. |

- If any of the three is missing or empty, Azure sending is **disabled**. The application logs one line,
  `[CONFIG] Azure disabled: set AZURE_IOTHUB_HOSTNAME, AZURE_DEVICE_ID and AZURE_DEVICE_KEY`, and keeps running.
  It never stops because of missing Azure settings.
- The device key is never printed to the log.
- The values follow the same precedence as the other settings: a real environment variable wins over `.env`.
- Telemetry is rate-limited to 1 send per 10 s per camera/tracker/event key (camera, object ID and frame number). Repeats inside the window are dropped.
- A warning is logged when a base64 image is above 240 KB, because Azure IoT Hub rejects messages over 256 KB.

> **Security warning: rotate the previous device key.**
> The Azure device key that used to be hardcoded in `src/azure_iot_manager.hpp` was committed to git and
> remains in the repository history, so anyone with read access to the repository can still see it.
> Rotate (regenerate) that device's primary key in the Azure portal and put the new key only in `.env` or the
> environment on the device. Do not paste keys into commits, issues, or documentation.

### Verification

Configuration parsing and the Azure settings rule have host-side tests with no DeepStream dependency:

```sh
g++ -std=c++17 -Wall -Wextra -o /tmp/test_env_config tests/test_env_config.cpp && /tmp/test_env_config
g++ -std=c++17 -Wall -Wextra -o /tmp/test_azure_settings tests/test_azure_settings.cpp && /tmp/test_azure_settings
```

The DeepStream application itself builds and runs only on the Jetson target (DeepStream 7.0 container).
Build it there with `make` (the default target produces `bin/techint_app_refined` from `src/main.cpp`).

### Known limitations

- The no-ROI group uses a zero polygon. This is the same approach the v1 config used for a
  camera without ROI. It has not been checked on hardware yet. If nvdsanalytics rejects it,
  change `envcfg::with_default_roi_groups` in `src/env_config.hpp` to emit `enable=0`.
- The column ROI coordinates in `roi-columna=` are per-camera 1920x1080 coordinates, the same space as
  nvdsanalytics `config-width` and `config-height`. The application scales them into each camera's tile
  of the mosaic for any `CAMERA_COUNT`, so the detector, the Azure crop and the ALIGN images use the same
  area. Only the v2 analytics config has been verified with align images (1x2 layout); v1 is untested.
- Event snapshots are written to `/workspace/techint_epp/events/`. This path is not yet driven by `APP_ROOT`.

## Benchmark (make bench)

`make bench` builds `bin/techint_app_refined`, runs the real RTSP pipeline with `BENCH=1`, and prints one line per second:

```
[BENCH] cam1 in=25.0 out=24.8 | cam2 in=25.0 out=14.2 WARN | probe_ms=11.2
```

- `in`: frames per second that enter the pipeline from each camera, counted at the decoder output (before the streammux).
- `out`: frames per second that leave the analytics stage for each camera, counted before the tiler.
- `WARN`: in that one-second window, `out` was below 90% of `in`, so that camera is falling behind.
- `probe_ms`: average time, in milliseconds, spent in the final output probe (`analytics_src_pad_buffer_probe`, including its JPEG and telemetry work) during that window.

Bench mode is `BENCH=1`. The real environment wins over `.env`, as with the other settings. In bench mode Azure is never configured, so no telemetry is sent, and the normal run is unchanged. Running the binary with `BENCH=1` directly has the same effect.

`make bench TEGRASTATS=1` also records `tegrastats --interval 1000` into `build/tegrastats.log`. It starts only when the `tegrastats` command exists and stops when the app exits.

### `make bench-nobgr` (experiment)

`make bench-nobgr` runs the same bench with `BENCH_NOBGR=1`. It is a throughput experiment, not a detection run:

- Removed from the pipeline: the tiler (`nvmultistreamtiler`), OSD (`nvdsosd`), the BGR conversion (`nvvideoconvert` and its capsfilter). The analytics output goes straight to a `fakesink`.
- OFF: the final probe, so the detection rules, the column check and event snapshots do not run.
- Kept: the per-camera `in` and `out` counters and the 1 s report line.
- `probe_ms` reads `0.0` in this mode, because the timed final probe is not attached.

To compare with the normal bench:

1. Run `make bench`, then `make bench-nobgr`, for at least 60 s each.
2. Use the same cameras and the same time of day, since scene load changes the numbers.
3. Compare the average `in` and `out` per camera across each run, and count the `WARN` lines in each run.

If `out` stays close to `in` only in the NOBGR run, the removed tiler/OSD/BGR path is part of the drops. The result says nothing about detection quality.

Caveats:

- With live RTSP the FPS is capped by the camera rate (25 fps here). The bench shows backpressure, meaning how well the pipeline keeps up with the cameras. It does not show maximum capacity. Measuring maximum capacity needs file input.
- Build and run inside the DeepStream container on the Jetson. The application does not compile on macOS, so `make -n bench` is only a dry run there.

## RTSP preview (make run-rtsp)

`make run-rtsp` runs NVIDIA's `deepstream-app` (not `bin/techint_app_refined`) with its sink set to RTSP output. It draws the annotated cameras as one tiled stream, so you can watch them from a Mac over SSH only, with no X11 or display on the Jetson.

On the Jetson, inside the DeepStream container:

```
make run-rtsp
```

On the Mac (needs `ffplay`, for example from `brew install ffmpeg`):

```
ffplay rtsp://JETSON_IP:8554/ds-test
```

- The container must expose the port: start it with `-p 8554:8554`, or with host networking.
- Port: `RTSP_PORT` (default `8554`), from the environment, `.env`, or the make command line: `make run-rtsp RTSP_PORT=8555`.
- Cameras, models and analytics come from the same variables as the app (`CAMERA_COUNT`, `CAMERA_n_URL`, `MODEL_VERSION`, `ANALYTICS_VERSION`, `APP_ROOT`). Precedence is the same: real environment, then `.env`, then defaults.
- `make render-rtsp` only writes the config to `build/rtsp/`. It does not need DeepStream, so you can run it on macOS to check the settings.
- The generated files contain the camera URLs with their credentials. They stay under `build/`, which is git-ignored. The make output never prints the URLs.

Caveat: this runs `deepstream-app`. It validates the cameras, the models and the ROI areas visually, but it does **not** run the app's own logic: PPE rules, cooldown, Azure telemetry and event snapshots are not active. Use `make run` to test those.

## Align check (make test-align)

`make test-align` checks whether the column ROI lines up with the scene. It builds the app, runs it once
with `ALIGN_MODE=1`, and exits by itself. It needs no Azure settings.

For each column camera (telemetry ids 557 and 558 with the default two cameras) it writes to `align/`:

- `cam_<id>_tile_roi.jpg`: the camera's tile of the mosaic, with the column ROI polygon drawn on it.
- `cam_<id>_azure.jpg`: the exact JPEG that would be sent to Azure, which is the bounding box of the polygon.

It also writes `mosaic_roi.jpg`: the full mosaic with every column ROI drawn.

The files are overwritten on each run, so git keeps at most two images per camera plus one mosaic.
After a run, commit them with `git add align && git commit`.

How to read them:

- In `cam_<id>_tile_roi.jpg` the polygon should sit on the column. If it is beside the column or on
  another part of the scene, the `roi-columna` coordinates need adjusting.
- `cam_<id>_azure.jpg` shows the same column, cropped to the polygon's bounding box.

Run it on the Jetson, inside the DeepStream container, with the cameras connected. It cannot run on a Mac.
Align mode skips PPE detection, Azure and the buzzer.
