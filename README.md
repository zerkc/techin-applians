# EPP detection (DeepStream C++)

C++ DeepStream 7.0 application that detects people in RTSP camera streams and checks PPE (helmet and vest) on each detected person. It writes JPEG evidence to `events/` and can send events to Azure IoT Hub.

> **Verification status**
> - Target device: Jetson `jetson01`, Ubuntu 22.04.4 LTS (jammy), kernel 5.15.148-tegra, aarch64. Reported by the user from `lsb_release -a` output.
> - JetPack 6.0 / L4T 36.x: **inferred** from the OS and kernel. Not verified.
> - The build and run steps below come from the Makefile, the source code, and the team's historical working recipe. Steps not run on the Jetson in this revision are marked **(not verified)**.

## Table of contents

1. [Quick start (TL;DR)](#quick-start-tldr)
2. [What the application does](#what-the-application-does)
3. [Requirements](#requirements)
4. [Step-by-step from zero](#step-by-step-from-zero)
5. [Verification checklist](#verification-checklist)
6. [Troubleshooting](#troubleshooting)
7. [Configuration reference](#configuration-reference)
8. [Repository layout](#repository-layout)
9. [Models and TensorRT engines](#models-and-tensorrt-engines)
10. [Rebuilding the parser libraries](#rebuilding-the-parser-libraries)
11. [Experimental configs and test utilities](#experimental-configs-and-test-utilities)
12. [Security notes](#security-notes)
13. [Known issues](#known-issues)
14. [Maintenance: backup, re-enter, reboot](#maintenance-backup-re-enter-reboot)

## Quick start (TL;DR)

Run on the Jetson host (`jetson01`). Replace `<repo-url>` with the repository URL. Skip the clone if the checkout already exists at `/home/techint/proyectos_techint/techint_epp`.

```sh
mkdir -p /home/techint/proyectos_techint && cd /home/techint/proyectos_techint
git clone <repo-url> techint_epp

xhost +
sudo docker run -it -u 0 --net=host --privileged --ipc=host --runtime=nvidia --gpus all -e DISPLAY=$DISPLAY -e XAUTHORITY=/tmp/.Xauthority -v /tmp/.X11-unix:/tmp/.X11-unix -v /home/techint/.Xauthority:/tmp/.Xauthority -v /home/techint/proyectos_techint:/workspace --name techint_deepstream_l4t_prod nvcr.io/nvidia/deepstream-l4t:7.0-triton-multiarch
```

Now you are inside the container. Run these commands there:

```sh
cd /workspace/techint_epp
make
./bin/techint_app
```

If `make` fails with `jpeglib.h: No such file`, install the dev headers first (see [Step 5](#step-5-inside-the-container-check-the-mount-and-dev-packages)).

## What the application does

- Two RTSP camera streams (`src/main.cpp`) feed one DeepStream pipeline built in code (`nvstreammux`, batch size 2). The pipeline contains a person detector (primary), a tracker, a helmet detector and a vest detector (secondary), and `nvdsanalytics` for the column ROI. Pad probes run the rules.
- Component IDs (`unique_component_id`) used by the rule logic:
  - `1`: person (primary detector, `config_infer_person.txt`)
  - `2`: helmet (secondary detector, `config_infer_cascos.txt`)
  - `3`: vest / sleeves (secondary detector, `config_infer_mangas.txt`)
- **Alarm rule** (`src/epp_processor.hpp`):
  - A person (component 1, class 0, confidence at least 15%) whose box overlaps a helmet or vest detection produces a rule match. Each match goes through the cooldown. If it passes, the app saves a JPEG and sends telemetry.
    - helmet class 1 -> `PERSONA SIN CASCO` (rule code 2, telemetry code 10)
    - vest class 1 -> `PERSONA CON MANGAS CORTAS` (rule code 3, telemetry code 11)
    - helmet class 0 -> `PERSONA CON CASCO` (rule code 1, telemetry code 20)
    - vest class 0 -> `PERSONA CON MANGAS LARGAS` (rule code 4, telemetry code 21)
  - **Discrepancy:** historical notes say events fire only for class 1 (infraction). The code does not filter that way, so class 0 matches also save and send. See Known issues.
- **Cooldown:** one event per camera and tracked person ID within the cooldown window. The code sets the window to **10 seconds** (`src/cooldown_manager.hpp:17`). Older documentation said 3 minutes; the code is the source of truth here, and the difference is listed in [Known issues](#known-issues).
- **Evidence:** a JPEG crop with 60 px of context is saved to `events/operario_<track_id>.jpg` (`src/epp_processor.hpp`). Column-obstruction events from the analytics ROI are saved to `events/columna_<cam>.jpg` (`src/probes.hpp`).
- **Azure:** events are sent over HTTPS to Azure IoT Hub (`src/azure_iot_manager.hpp`). See [Security notes](#security-notes).

## Requirements

- NVIDIA Jetson (aarch64) with JetPack that provides CUDA 12.2 and TensorRT. JetPack 6.0 is **inferred**, not verified.
- DeepStream 7.0. The historical setup runs it inside the Docker image `nvcr.io/nvidia/deepstream-l4t:7.0-triton-multiarch` (**not verified on hardware** for this repo).
- Docker with the NVIDIA runtime (see Step 1).
- Inside the container: GStreamer and GLib dev files (`pkg-config` must find `gstreamer-1.0` and `glib-2.0`), libjpeg, libcurl, OpenSSL (`libssl`, `libcrypto`). Install the extra packages only if the build reports them missing.
- The repository must be visible at `/workspace/techint_epp` inside the container (see [Path requirement](#path-requirement)).

## Step-by-step from zero

### Step 1: Host preparation (Jetson, outside the container)

Check the OS and Docker runtime:

```sh
lsb_release -a
cat /etc/nv_tegra_release        # L4T release (file present on Jetson; not verified in this document)
docker --version
sudo docker info | grep -i runtime
```

Expected: `docker info` lists an `nvidia` runtime. If it does not, install or configure the NVIDIA container runtime for JetPack before continuing. **Not verified** on `jetson01`.

### Step 2: Clone the repository on the host

The container mounts the host directory `/home/techint/proyectos_techint` as `/workspace`. The repository must therefore sit at:

```text
host:      /home/techint/proyectos_techint/techint_epp
container: /workspace/techint_epp
```

```sh
mkdir -p /home/techint/proyectos_techint && cd /home/techint/proyectos_techint
git clone <repo-url> techint_epp
cd techint_epp
git status
```

Optional: check out the branch you need, for example `git checkout chore/cleanup-and-readme`.

### Step 3: Create the container

Run this from the host. It enables X11 forwarding for the optional display and mounts the repository:

```sh
xhost +
sudo docker run -it -u 0 --net=host --privileged --ipc=host --runtime=nvidia --gpus all -e DISPLAY=$DISPLAY -e XAUTHORITY=/tmp/.Xauthority -v /tmp/.X11-unix:/tmp/.X11-unix -v /home/techint/.Xauthority:/tmp/.Xauthority -v /home/techint/proyectos_techint:/workspace --name techint_deepstream_l4t_prod nvcr.io/nvidia/deepstream-l4t:7.0-triton-multiarch
```

Notes:
- `xhost +` disables X access control for every user on the machine. Use it only on a device you control.
- The container runs as root (`-u 0`) and privileged. Files it writes into the mount, including `events/`, are owned by root on the host.
- If you see `Conflict. The container name "/techint_deepstream_l4t_prod" is already in use`, see [Troubleshooting](#troubleshooting).

### Step 4: Re-enter the container later

Do not create a new container each time. Use the existing one:

```sh
docker exec -it techint_deepstream_l4t_prod bash
```

If the container is stopped, start it again with `sudo docker start -ai techint_deepstream_l4t_prod` (standard Docker; **not verified** on this host). Remove a stale container with `sudo docker rm -f techint_deepstream_l4t_prod` and recreate it with Step 3.

### Step 5: Inside the container, check the mount and dev packages

```sh
cd /workspace/techint_epp
ls
ls /opt/nvidia/deepstream/deepstream
```

Install dev packages **only if** the build reports missing headers such as `jpeglib.h: No such file`:

```sh
apt-get update && apt-get install -y libjpeg-dev libcurl4-openssl-dev libssl-dev pkg-config
```

If `make` is not found, install the build tools. **Not verified** whether the container already ships them:

```sh
apt-get install -y make g++
```

### Step 6: Build

Option A (recommended): `make` from the repository root. See [Build with make](#build-with-make).

Option B: manual `g++` commands with no `make`. See [Build without make](#build-without-make).

### Step 7: Create the events directory (optional)

`events/` is tracked in git (through `events/.gitkeep`), so it already exists after a clone. This command is harmless:

```sh
mkdir -p /workspace/techint_epp/events
```

### Step 8: Run

```sh
cd /workspace/techint_epp
./bin/techint_app                                  # foreground; Ctrl+C to stop
./bin/techint_test_video /path/to/video.mp4        # file input instead of cameras
```

Run in the background with logs:

```sh
nohup ./bin/techint_app > /workspace/techint_epp/events/output.log 2>&1 &
```

The first run builds TensorRT engines if the `.engine` files are missing or incompatible. This takes minutes. See [Models and TensorRT engines](#models-and-tensorrt-engines).

## Verification checklist

After the build:

- [ ] `ls -l /workspace/techint_epp/bin` shows `techint_app` and `techint_test_video`, both executable.
- [ ] `make -n` (or the manual commands) completed with no `error:` lines. **(not verified on hardware)**

After the first run of `./bin/techint_test_video /path/to/video.mp4` (or `./bin/techint_app` with live cameras):

- [ ] The process starts and loads the three models without `Failed to` or `No such file` errors.
- [ ] On the first run, nvinfer logs that it is building a TensorRT engine. Later runs start faster. **(not verified on hardware)**
- [ ] Rule messages appear on the console when a rule matches, for example `[REGLA COMPILADA] ... PERSONA SIN CASCO` (text from `src/epp_processor.hpp`).
- [ ] JPEG files appear in `events/` (`operario_<id>.jpg`, `columna_<cam>.jpg`).
- [ ] Each person gets at most one event per camera within the cooldown window.
- [ ] `git status` in the repository shows the regenerated engines as modified if nvinfer rebuilt them. Decide whether to keep them.

## Troubleshooting

| Symptom | Likely cause | Fix |
|---------|--------------|-----|
| `jpeglib.h: No such file or directory` during build | libjpeg dev headers missing in the container | `apt-get update && apt-get install -y libjpeg-dev` |
| `curl/curl.h` or `openssl/*.h` not found | libcurl / OpenSSL dev headers missing | `apt-get install -y libcurl4-openssl-dev libssl-dev` |
| `gst/gst.h: No such file or directory` during compile | `pkg-config` missing or GStreamer/GLib dev files not installed (the Makefile silently uses empty flags) | `apt-get install -y pkg-config`, then check that `pkg-config --cflags gstreamer-1.0 glib-2.0` prints paths **(not verified)** |
| `make: command not found` | `make` not installed in the container | `apt-get install -y make g++` **(not verified)** |
| `error while loading shared libraries: libnvds_*.so` at run time | DeepStream `lib/` not on the loader path | The build adds `-rpath /opt/nvidia/deepstream/deepstream/lib`. Confirm it exists: `ls /opt/nvidia/deepstream/deepstream/lib`. For a manual one-off run: `export LD_LIBRARY_PATH=/opt/nvidia/deepstream/deepstream/lib:/usr/local/cuda/lib64:$LD_LIBRARY_PATH` |
| `cannot open shared object file: libcudart.so` | CUDA lib path missing | Confirm `/usr/local/cuda/lib64` exists; same `LD_LIBRARY_PATH` fix as above |
| `No display` / `cannot open display` / window does not show | X11 not forwarded | Run `xhost +` on the host before `docker run`; check `echo $DISPLAY` inside the container. The app runs without a display; this only affects GUI output **(not verified)** |
| Container name in use: `Conflict. The container name ... is already in use` | Old container exists | `sudo docker rm -f techint_deepstream_l4t_prod`, then recreate (Step 3), or `docker exec -it techint_deepstream_l4t_prod bash` if it is running |
| `Permission denied` writing to `events/` | Container runs as root, so files on the mount are root-owned | On the host: `sudo chown -R $USER:$USER /home/techint/proyectos_techint/techint_epp/events` **(inference; not verified)** |
| Engine rebuild is very slow on first run | nvinfer builds TensorRT engines from ONNX when `.engine` is missing or incompatible | Wait for it to finish. Do not interrupt. Later runs reuse the engine |
| `custom-lib-path` not found / nvinfer cannot load parser | `.so` file missing or path wrong | Check `ls custom/impl_*/*.so`. Rebuild with `make libs` (overwrites tracked `.so` files; check `git diff --stat`) |
| `RTSP unreachable` / no frames from cameras | Camera offline, wrong IP/port/path, network not routed, or stream codec is not H.265 | `ping <camera-ip>` from the Jetson; the pipeline uses `rtph265depay` and `h265parse`, so the stream must be H.265 **(not verified)** |
| `Falta pasar el path del video.` (message is in Spanish, from source) | No video path argument given | Pass the path, for example `/workspace/videos/sample.mp4`. The file must be visible inside the container, so keep it under `/workspace` |
| Running `./bin/techint_test_video` with no argument | Expected | It prints an error and exits non-zero. Pass the video path |
| `Unknown element nvstreammux / nvinfer / nvdsanalytics` | DeepStream plugins not visible to GStreamer | `gst-inspect-1.0 nvstreammux`; confirm you are inside the DeepStream container |
| No JPEGs in `events/` | No rule matched yet, or cooldown blocked it, or wrong directory | Check console output for `[REGLA COMPILADA]` and `[COOLDOWN`; the app writes to the absolute path `/workspace/techint_epp/events/` |
| Events arrive at Azure with errors | Azure credentials invalid, rotated, or TLS issue | See [Security notes](#security-notes). Do not print credentials in logs |

## Configuration reference

### Active configs (loaded by the main app)

The pipeline is built in code. These are the files the active binaries load, verified from `src/main.cpp` and `src/main_test_video.cpp`:

| File | Loaded by | What it controls |
|------|-----------|------------------|
| `configs/config_infer_person.txt` | both apps, primary detector (`pgie`) | Person detector. `onnx-file=.../modelos/operario08.onnx`, labels `configs/labels_persona.txt` (80 lines, matches `num-detected-classes=80`), parser `custom/impl_yolov8_80clases/...so` |
| `configs/config_infer_cascos.txt` | both apps, secondary detector (`sgie1`, component 2) | Helmet detector. `model-file=.../modelos/helmet08.onnx`, labels `configs/labels_cascos.txt` (2 classes), parser `custom/impl_cascos/...so` |
| `configs/config_infer_mangas.txt` | both apps, secondary detector (`sgie2`, component 3) | Vest / sleeves detector. `model-file=.../modelos/vest08.onnx`, labels `configs/labels_mangas.txt` (2 classes), parser `custom/impl_vest/...so` |
| `configs/config_nvdsanalytics.txt` | `src/main.cpp` only (line 75) | Column obstruction ROI analytics (`nvdsanalytics`) |
| `/opt/nvidia/deepstream/deepstream/samples/configs/deepstream-app/config_tracker_NvDCF_perf.yml` | both apps (`ll-config-file`) | Tracker config. **This is the DeepStream samples copy**, not the copy in `configs/`. The repo copy `configs/config_tracker_NvDCF_perf.yml` is not referenced by active code |

Key `.txt` paths in these configs are absolute under `/workspace/techint_epp/`. They work only when the repo is at that path inside the container.

Note the model key difference: `config_infer_person.txt` uses `onnx-file`, while `config_infer_cascos.txt` and `config_infer_mangas.txt` use `model-file`. Both are read by nvinfer. Which key DeepStream 7.0 expects for each model type **(not verified on hardware)**.

### Other settings in code

| Setting | Location | Current value |
|---------|----------|---------------|
| RTSP camera URLs (2 cameras) | `src/main.cpp`, lines 64–65 | Hardcoded, include credentials (see Security notes) |
| Person confidence threshold for rules | `src/epp_processor.hpp` (`conf_persona < 15.0f`) | 15% |
| Event cooldown per camera and person ID | `src/cooldown_manager.hpp:17` | 10 seconds |
| Azure IoT Hub host, device ID, device key | `src/azure_iot_manager.hpp`, lines 76–78 | Hardcoded (see Security notes) |
| TLS certificate verification for Azure | `src/azure_iot_manager.hpp`, line 124 | Disabled (`CURLOPT_SSL_VERIFYPEER` = 0) |
| Build variables | `Makefile` | `DS_ROOT`, `CUDA_ROOT`, `CXX`, `CXXSTD` (default `c++11`), `CXXFLAGS` |

### How to change cameras

1. Edit `src/main.cpp` lines 64–65 (RTSP URLs).
2. Rebuild the app: `make app`.
3. Restart `./bin/techint_app`.

Do not commit the URLs with real credentials (see Security notes).

### How to change models

1. Put the new `.onnx` file in `modelos/`.
2. Point `onnx-file` (or `model-file`) and `model-engine-file` in the relevant `configs/config_infer_*.txt` at it.
3. Make sure `num-detected-classes` and the labels file match the model's output.
4. Make sure the parser `custom-lib-path` matches the model's output format. Rebuild with `make libs` if the parser source changed.
5. Run once. nvinfer builds the new `.engine` (minutes).

## Repository layout

Current tree, verified with `git ls-files` and the working tree. Untracked but project-owned: `Makefile`, `README.md`.

```text
.
├── .gitignore                       ignores build/, bin/, *.o, *.d, *.log, events/*.jpg, __pycache__/
├── Makefile                         builds bin/techint_app and bin/techint_test_video; make libs for parser .so
├── README.md                        this file
├── analytics/                       alternate nvdsanalytics configs (experimental)
│   ├── config_analytics.txt
│   ├── config_analytics_camara_554.txt
│   └── prod_analytics_5cams.txt
├── configs/                         DeepStream / nvinfer / tracker / labels configs
│   ├── config_infer_person.txt           ACTIVE  primary detector (person)
│   ├── config_infer_cascos.txt           ACTIVE  secondary detector (helmet)
│   ├── config_infer_mangas.txt           ACTIVE  secondary detector (vest)
│   ├── config_nvdsanalytics.txt          ACTIVE  column ROI analytics (main.cpp)
│   ├── labels_persona.txt                ACTIVE  80 labels for config_infer_person.txt
│   ├── labels_cascos.txt, labels_mangas.txt ACTIVE  2 labels each
│   ├── config_tracker_NvDCF_perf.yml     NOT USED by active code (app uses the DeepStream samples copy)
│   └── other config_infer_*.txt, deepstream_app*.txt  experimental (see below)
├── custom/                          custom nvinfer bbox parser libraries
│   ├── impl_yolov8_80clases/        .so (tracked) + source  <- person
│   ├── impl_cascos/                 .so (tracked) + source  <- helmet
│   ├── impl_vest/                   .so (tracked) + source  <- vest
│   └── impl_person/                 legacy YOLOv3 parser, own Makefile, not wired into root Makefile
├── events/                          output JPEGs (only .gitkeep is tracked)
├── labels/                          labels used only by experimental configs
├── modelos/                         ONNX models and Jetson TensorRT engines (*_b1_gpu0_fp16.engine), tracked
├── odd/tasks/                       ODD feature tracking document
├── prueba-iot/                      prueba_jetson.py, IoT test script (experimental)
├── src/                             application sources
│   ├── main.cpp                     main app: 2 RTSP cameras -> bin/techint_app
│   ├── main_test_video.cpp          same pipeline from a video file -> bin/techint_test_video
│   ├── probes.hpp                   pad probes, column events
│   ├── epp_processor.hpp            person/PPE rule logic, event save
│   ├── epp_utils.hpp                event file naming (paths hardcoded)
│   ├── cooldown_manager.hpp         per-camera/per-person cooldown
│   ├── analytics_*.hpp, analitica_columna.hpp, analytics_structs.hpp  column ROI analytics helpers
│   ├── azure_iot_manager.hpp        Azure IoT Hub HTTPS client (credentials hardcoded)
│   ├── guardar_jpeg.hpp             JPEG save helpers
│   ├── base64.hpp, base64_utils.hpp base64 encoding
│   ├── compresor_ram.hpp            libjpeg in-memory output destination
│   └── hardware_detector.hpp        hardware and camera info detection
├── test_laboratorio/                lab test programs and video extractor (experimental, not in Makefile)
├── enviar_a_azure_iot.py            Azure IoT send script (experimental)
├── test_directo_azure.cpp           direct libcurl test to Azure (experimental, not in Makefile)
└── test_*.py                        Azure IoT connectivity / payload tests (experimental)
```

Generated, not tracked: `build/` (object files and `.d` dependency files), `bin/` (binaries).

## Models and TensorRT engines

- `modelos/*.onnx` are the source models. The active configs use `operario08.onnx` (person), `helmet08.onnx` (helmet), and `vest08.onnx` (vest).
- `modelos/*_b1_gpu0_fp16.engine` are TensorRT engines built for this device class. Each config references its engine with `model-engine-file`.
- If an engine is missing or incompatible with the device or TensorRT version, nvinfer builds it from the ONNX on first run. This takes minutes.
- After a run on a new device, check `git status`. A regenerated engine shows up as a modified tracked file. Decide whether to keep it.

## Rebuilding the parser libraries

The active configs load these prebuilt libraries:

| Library | Source | Used by |
|---------|--------|---------|
| `custom/impl_yolov8_80clases/libnvdsinfer_custom_yolov8_80clases.so` | `nvdsinfer_custom_yolov8_80clases.cpp` | `config_infer_person.txt` |
| `custom/impl_cascos/libnvdsinfer_custom_impl_cascos.so` | `nvdsparsebbox_Yolo.cpp` | `config_infer_cascos.txt` |
| `custom/impl_vest/libnvdsinfer_custom_impl_vest.so` | `nvdsparsebbox_Yolo.cpp` | `config_infer_mangas.txt` |

To rebuild them:

```sh
make libs
```

`make libs` overwrites the tracked `.so` files in place. Check `git diff --stat` before committing. `make` and `make all` do not rebuild them.

`custom/impl_person/` has its own `Makefile` that builds `libnvdsinfer_person.so` and a legacy YOLOv3 parser. It is not wired into the root Makefile. Its `make clean` deletes tracked `.so` files, so do not run it casually. **Not verified.**

## Experimental configs and test utilities

These files are **not** built by the Makefile and are not used by the main app. Descriptions come from reading each file's header and console messages. Anything not run is **unverified**.

| File | What it appears to do | Status |
|------|-----------------------|--------|
| `configs/deepstream_app*.txt`, `configs/config_infer_*` variants, `analytics/*.txt` | Alternate entry points for the stock `deepstream-app`, for example `deepstream-app -c configs/deepstream_app_config.txt` | Unverified. `deepstream_app_config.txt` points at `/workspace/videos/*.mp4`, which is not in this repo |
| `configs/config_infer_person_test.txt`, `config_infer_roi_80clases.txt`, and similar | Experiments with other models, ROIs, or labels | Unverified |
| `labels/` | Label files for some experimental configs (for example `config_infer_casco.txt`, `config_infer_primary_yolov8.txt`) | Not used by active configs |
| `test_laboratorio/main_test_video_save.cpp` | Modular test: analyzes a video frame by frame and prints results | Unverified. Uses absolute `/workspace/techint_epp` includes |
| `test_laboratorio/test_video_real.cpp`, `test_laboratorio/extractor_video.py` | Lab extractors for `impresora030.mp4` | Unverified. The video is not in this repo (`videos/` is absent) |
| `test_laboratorio/test_indumentaria_plano.cpp` | Lab test that runs a video through the models and prints detections (from console banners) | Unverified |
| `test_laboratorio/test_receptor_real.cpp`, `test_laboratorio/test_receptor_premium.cpp` | Lab programs that build an event with a JPEG and report or store it (from console banners) | Unverified |
| `test_laboratorio/componentes.hpp`, `reglas_laboratorio.hpp` | Helper headers for the lab programs (pipeline setup, rules) | Unverified |
| `test_directo_azure.cpp` | Direct libcurl request to Azure IoT Hub that reports the network result | Unverified. Not built by Makefile. Contains credential handling; see Security notes |
| `test_ping_azure.py` | Azure IoT connectivity check using `azure-iot-device` (MQTT) | Unverified. Contains a hardcoded connection string |
| `test_payload_azure.py` | Sends a structured test payload to Azure IoT Hub | Unverified. Contains a hardcoded connection string |
| `test_plano_azure.py` | Sends a single-line flat payload to test size handling | Unverified. Contains a hardcoded connection string |
| `test_premium_azure.py` | Sends to a second IoT Hub, device `jetson01` | Unverified. Contains a hardcoded connection string |
| `enviar_a_azure_iot.py` | Sends an event over HTTPS with `requests`; its header comment says SSL verification is bypassed (`verify=False`) | Unverified. Hub and device ID hardcoded |
| `prueba-iot/prueba_jetson.py` | Sends random test data to IoT Hub over WebSockets | Unverified. Contains a hardcoded connection string |

Run one of these only if you know what it sends and where. Several send data to the live Azure IoT Hub.

## Security notes

Do not paste secret values into issues, commits, chat, or logs. Reference files and line numbers instead.

1. **RTSP credentials are hardcoded** in `src/main.cpp`, lines 64–65. Rotate the camera password. Move the URLs to environment variables or an untracked local config, and read them at startup.
2. **Azure IoT Hub host and device key are hardcoded** in `src/azure_iot_manager.hpp`, around lines 76–78. Rotate the device key (regenerate the SharedAccessKey in Azure), then load it from the environment.
3. **Azure connection strings with `SharedAccessKey` are hardcoded** in the Python test scripts: `test_premium_azure.py`, `test_ping_azure.py`, `test_payload_azure.py`, `test_plano_azure.py`, and `prueba-iot/prueba_jetson.py`. Rotate those keys too. Remove them from the files and load them from the environment.
4. **TLS certificate verification is disabled** for the Azure request: `CURLOPT_SSL_VERIFYPEER` is set to `0` in `src/azure_iot_manager.hpp`, line 124. Enable it before production use.
5. **Secrets remain in git history** even after removal from the working tree. Rotate them regardless of cleanup.
6. **Container privileges:** the run command uses `--privileged`, `-u 0`, and `xhost +`. This is convenient for hardware and display access but widens the attack surface. Tighten it when you can.
7. **Hardcoded paths** `/workspace/techint_epp` in sources and configs (see Path requirement).

## Known issues

1. **Cooldown documentation mismatch.** Older documentation said 3 minutes per ID. The code sets 10 seconds (`src/cooldown_manager.hpp:17`), with a comment saying it was lowered for a live multi-operator test. Confirm the intended value before relying on either number.
2. **Model key difference:** `config_infer_person.txt` uses `onnx-file`; `config_infer_cascos.txt` and `config_infer_mangas.txt` use `model-file`. Confirm DeepStream 7.0 accepts each on the target **(not verified on hardware)**.
3. **Tracker config is not from the repo:** the app loads the DeepStream samples copy of `config_tracker_NvDCF_perf.yml`. The repo copy in `configs/` is unused. Keep both in sync or remove the unused one.
4. **Hardcoded `/workspace/techint_epp` paths** in sources and configs. The repo must live at that path inside the container.
5. Several experimental files reference `/workspace/videos/` or `videos/` (not in the repo).
6. **Event rule mismatch.** Historical notes say events fire only for infraction class 1 (helmet absent or short sleeves). The code (`src/epp_processor.hpp`, rule codes 1–4) also saves and sends events for compliant class 0 matches, subject to the cooldown. Confirm the intended behavior and filter class 0 if needed; the change belongs in the rule loop.

## Maintenance: backup, re-enter, reboot

Back up the sources and configs (adjust the date format if you prefer):

```sh
tar -czvf /home/techint/backup_techint_epp_$(date +%Y%m%d).tar.gz /home/techint/proyectos_techint/techint_epp/src /home/techint/proyectos_techint/techint_epp/configs
```

After a Jetson reboot:

1. Re-run `xhost +` on the host (X access control resets).
2. Start the container: `sudo docker start -ai techint_deepstream_l4t_prod` (standard Docker; **not verified** on this host). If it does not exist, recreate it with Step 3.
3. Re-enter a running container with `docker exec -it techint_deepstream_l4t_prod bash`.
4. Relaunch the app: `cd /workspace/techint_epp && ./bin/techint_app`.

To start over, remove the container with `sudo docker rm -f techint_deepstream_l4t_prod` and follow Step 3 again. This does not delete the repository on the host, because it lives in the mounted directory.

## Build with make

Run inside the container, from `/workspace/techint_epp`:

```sh
make            # builds bin/techint_app and bin/techint_test_video
make app        # only bin/techint_app
make test_video # only bin/techint_test_video
make help       # list targets
```

Override paths when DeepStream or CUDA lives elsewhere:

```sh
make DS_ROOT=/opt/nvidia/deepstream/deepstream CUDA_ROOT=/usr/local/cuda
make CXXSTD=c++17   # only if the sources need a newer standard (not verified)
```

Build outputs go to `bin/` (binaries) and `build/` (objects and `.d` dependency files). Header changes in `src/*.hpp` trigger rebuilds.

Clean:

```sh
make clean        # removes bin/ and build/
make clean-libs   # removes the three parser .so files (tracked in git; restore with git restore)
```

**Not verified on hardware:** the Makefile has not been run on the Jetson in this revision. The `-std=c++11`, link libraries, and `-rpath` settings come from the sources and the team's historical recipe.

## Build without make

Run inside the container, from `/workspace/techint_epp`:

```sh
mkdir -p bin

g++ -O2 -Wall -Wno-deprecated-declarations -std=c++11 -I/opt/nvidia/deepstream/deepstream/sources/includes -I/usr/local/cuda/include $(pkg-config --cflags gstreamer-1.0 glib-2.0) src/main.cpp -o bin/techint_app -Wl,-rpath,/opt/nvidia/deepstream/deepstream/lib -Wl,-rpath,/usr/local/cuda/lib64 -L/opt/nvidia/deepstream/deepstream/lib -L/usr/local/cuda/lib64 $(pkg-config --libs gstreamer-1.0 glib-2.0) -lnvdsgst_meta -lnvds_meta -lnvbufsurface -lnvbufsurftransform -lcudart -ljpeg -lcurl -lssl -lcrypto

g++ -O2 -Wall -Wno-deprecated-declarations -std=c++11 -I/opt/nvidia/deepstream/deepstream/sources/includes -I/usr/local/cuda/include $(pkg-config --cflags gstreamer-1.0 glib-2.0) src/main_test_video.cpp -o bin/techint_test_video -Wl,-rpath,/opt/nvidia/deepstream/deepstream/lib -Wl,-rpath,/usr/local/cuda/lib64 -L/opt/nvidia/deepstream/deepstream/lib -L/usr/local/cuda/lib64 $(pkg-config --libs gstreamer-1.0 glib-2.0) -lnvdsgst_meta -lnvds_meta -lnvbufsurface -lnvbufsurftransform -lcudart -ljpeg -lcurl -lssl -lcrypto
```

Notes:
- If a link error names a library you do not have, the historical working recipe linked only `-lnvds_meta -lnvdsgst_meta -ljpeg -lcurl -lcrypto` with `-O3 -std=c++11`. Use that set as a fallback **(not verified)**.
- If `-std=c++11` fails to compile, try `-std=c++14` or `-std=c++17` **(not verified)**.
- The manual commands do not compile the parser libraries. Use `make libs` for those, or use the tracked `.so` files as they are.

## Run

### Main app (RTSP cameras)

```sh
cd /workspace/techint_epp
./bin/techint_app
```

- Camera URLs are hardcoded in `src/main.cpp`, lines 64–65. Change them there and rebuild.
- The cameras must be reachable from the Jetson over RTSP with H.265 streams (the pipeline uses `rtph265depay` and `h265parse`).

**Not verified on hardware.**

### Test with a video file

```sh
cd /workspace/techint_epp
./bin/techint_test_video /path/to/video.mp4
```

Without an argument the program prints an error and exits non-zero. It uses the same person, helmet, and vest configs as the main app, but without the column analytics config.

**Not verified on hardware.**
