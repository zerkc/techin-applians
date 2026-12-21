# Standalone build for the refinement copy of the main app (src/main.cpp).
# Produces bin/techint_app_refined, so the original bin/techint_app is never touched.
# Target: Jetson aarch64, DeepStream 7.0 (run inside the DeepStream container).
#
# This file is self-contained: it does NOT include the root Makefile.
# Copy it to the repo root as Makefile.refine and always call it with -f.
#
# Usage (from /workspace/techint_epp):
#   make -f Makefile.refine              Build bin/techint_app_refined (default)
#   make -f Makefile.refine run          Build and run in foreground (Ctrl+C to stop)
#   make -f Makefile.refine run-bg       Build and run in background (log: events/refined_output.log)
#   make -f Makefile.refine logs         Follow the background log
#   make -f Makefile.refine bench        Build and run with BENCH=1 (per-camera FPS, Azure off); TEGRASTATS=1 also logs tegrastats
#   make -f Makefile.refine bench-nobgr  Same as bench plus BENCH_NOBGR=1: no tiler/OSD/BGR, detections off (experiment)
#   make -f Makefile.refine stop         Stop the background run
#   make -f Makefile.refine check-env    Check DeepStream and configs are present
#   make -f Makefile.refine clean-refined
#   make -f Makefile.refine refine-help
#   make run-rtsp                        Render and run NVIDIA deepstream-app with RTSP output (view with ffplay; see README)
#   make render-rtsp                     Render build/rtsp/ only (works on macOS, no DeepStream needed)
#   make test-buzzer                     Buzzer unit tests, then the Nano sound check (needs BUZZER_ENABLED=1; see README)
#   make test-align                      Build and run ALIGN_MODE=1: writes align/ (tile + Azure crop per column camera, mosaic ROI), then exits
#
# Overrides:
#   REFINED_SRC=src/main_refined.cpp   work on a copy of main.cpp
#   REFINED_BIN=bin/my_name            output binary name
#   DS_ROOT=/path CUDA_ROOT=/path      non-default install locations
#   RTSP_PORT=8554                     RTSP output port for run-rtsp (env, .env or make variable)

DS_ROOT   ?= /opt/nvidia/deepstream/deepstream
CUDA_ROOT ?= /usr/local/cuda
CXX       ?= g++
CXXSTD    ?= c++11
CXXFLAGS  ?= -O2 -Wall -Wno-deprecated-declarations

REFINED_SRC ?= src/main.cpp
REFINED_BIN ?= bin/techint_app_refined
REFINED_OBJ := build/refined_$(notdir $(REFINED_SRC:.cpp=.o))
LOG_FILE    ?= events/refined_output.log

DS_INC    := -I$(DS_ROOT)/sources/includes -I$(CUDA_ROOT)/include
DS_LIBDIR := $(DS_ROOT)/lib
HDRS      := $(wildcard src/*.hpp)

# GStreamer and GLib come from pkg-config.
PKG_CFLAGS := $(shell pkg-config --cflags gstreamer-1.0 glib-2.0 2>/dev/null)
PKG_LIBS   := $(shell pkg-config --libs gstreamer-1.0 glib-2.0 2>/dev/null)

LDLIBS := $(PKG_LIBS) \
	-L$(DS_LIBDIR) -lnvdsgst_meta -lnvds_meta -lnvbufsurface -lnvbufsurftransform \
	-L$(CUDA_ROOT)/lib64 -lcudart \
	-ljpeg -lcurl -lssl -lcrypto
LDFLAGS := -Wl,-rpath,$(DS_LIBDIR) -Wl,-rpath,$(CUDA_ROOT)/lib64

# Runtime loader path for run / run-bg.
export LD_LIBRARY_PATH := $(DS_LIBDIR):$(CUDA_ROOT)/lib64:$(LD_LIBRARY_PATH)

.DEFAULT_GOAL := refined
.PHONY: refined run run-bg bench bench-nobgr run-rtsp render-rtsp test-buzzer test-align logs stop check-env clean-refined refine-help

refined: $(REFINED_BIN)

$(REFINED_BIN): $(REFINED_OBJ) | bin
	$(CXX) -o $@ $^ $(LDFLAGS) $(LDLIBS)

$(REFINED_OBJ): $(REFINED_SRC) $(HDRS) | build
	$(CXX) $(CXXFLAGS) -std=$(CXXSTD) $(DS_INC) $(PKG_CFLAGS) -MMD -MP -c -o $@ $<

bin build:
	mkdir -p $@

# Configs use absolute /workspace/techint_epp/... paths, so run inside the container.
check-env:
	@test -d $(DS_ROOT) || { echo "DeepStream not found at $(DS_ROOT) (are you inside the container?)"; exit 1; }
	@test -d /workspace/techint_epp/configs || echo "WARNING: /workspace/techint_epp/configs missing; configs use absolute paths there"

run: refined check-env
	./$(REFINED_BIN)

run-bg: refined check-env
	@mkdir -p $(dir $(LOG_FILE))
	nohup ./$(REFINED_BIN) > $(LOG_FILE) 2>&1 &
	@echo "Started in background. Logs: $(LOG_FILE) (make -f Makefile.refine logs / stop)"

# Benchmark: BENCH=1 prints per-camera in/out FPS and probe_ms once per second (Azure is not configured).
# TEGRASTATS=1 also records tegrastats into build/tegrastats.log when the command exists; stopped when the app exits.
# bench-nobgr shares this recipe with BENCH_ENV set per target: BENCH_NOBGR=1 removes tiler, OSD and BGR (experiment, detections off).
bench bench-nobgr: refined check-env
	@if [ "$(TEGRASTATS)" = "1" ]; then \
	  if command -v tegrastats >/dev/null 2>&1; then \
	    mkdir -p build; tegrastats --interval 1000 > build/tegrastats.log 2>&1 & \
	    TEGRA_PID=$$!; trap 'kill $$TEGRA_PID 2>/dev/null' EXIT; \
	    echo "tegrastats log: build/tegrastats.log (recorded until the app exits)"; \
	  else \
	    echo "TEGRASTATS=1 ignored: tegrastats not found on this host"; \
	  fi; \
	fi; \
	$(BENCH_ENV) ./$(REFINED_BIN)

bench: BENCH_ENV := BENCH=1
bench-nobgr: BENCH_ENV := BENCH=1 BENCH_NOBGR=1

# RTSP preview: runs NVIDIA deepstream-app (not bin/techint_app_refined) with its sink set to RTSP output (type=4).
# Settings use the same rules as the app (environment > .env > defaults). Output goes to build/rtsp/.
# render-rtsp needs no DeepStream, so it can be checked on macOS. Camera URLs are never printed.
RTSP_RENDER := sh scripts/render_rtsp_config.sh

render-rtsp:
	@RTSP_PORT='$(RTSP_PORT)' $(RTSP_RENDER) render

# unset DISPLAY: without it EGL tries X11 and fails with "Authorization required" over SSH.
run-rtsp: check-env render-rtsp
	@command -v deepstream-app >/dev/null 2>&1 || { echo "ERROR: deepstream-app not found on PATH (run inside the DeepStream container)" >&2; exit 1; }
	@port=$$(RTSP_PORT='$(RTSP_PORT)' $(RTSP_RENDER) port) && echo "[RTSP] View on your Mac: ffplay rtsp://<jetson-ip>:$$port/ds-test"
	@unset DISPLAY; deepstream-app -c build/rtsp/deepstream_app_rtsp.txt

# Buzzer check: host unit tests first, then tools/probar_buzzer.cpp against the real Nano.
# Reads BUZZER_ENABLED / BUZZER_DEVICE like the app (environment > .env). Needs no DeepStream, only g++.
TEST_STD ?= c++17

test-buzzer: | build
	$(CXX) -std=$(TEST_STD) -Wall -Wextra -pthread -o build/test_buzzer tests/test_buzzer.cpp
	./build/test_buzzer
	@echo "test_buzzer: unit tests passed"
	$(CXX) -std=$(TEST_STD) -Wall -Wextra -pthread -o build/probar_buzzer tools/probar_buzzer.cpp
	./build/probar_buzzer

# Align check: ALIGN_MODE=1 captures one tile (with the column ROI drawn) and one Azure crop per column camera,
# plus the full mosaic with every ROI, into align/ inside the repo so the images can be committed.
# The app exits by itself. Azure, PPE and the buzzer are not used. Needs the Jetson (cameras, DeepStream).
test-align: refined check-env
	ALIGN_MODE=1 ALIGN_DIR='$(CURDIR)/align' ./$(REFINED_BIN)
	@echo "test-align: files in align/ (overwritten on each run):"
	@echo "  cam_<id>_tile_roi.jpg   tile of the mosaic with the column ROI drawn (one per column camera)"
	@echo "  cam_<id>_azure.jpg      exact JPEG that would go to Azure: bounding box of the ROI (one per column camera)"
	@echo "  mosaic_roi.jpg          full mosaic with every column ROI drawn"
	@echo "Commit the new images with: git add align && git commit -m 'chore: update align captures'"

logs:
	tail -f $(LOG_FILE)

stop:
	pkill -f $(notdir $(REFINED_BIN)) || echo "not running"

clean-refined:
	rm -f $(REFINED_BIN) $(REFINED_OBJ) $(REFINED_OBJ:.o=.d)

refine-help:
	@echo "make -f Makefile.refine [refined|run|run-bg|logs|stop|check-env|clean-refined]"
	@echo "  refined        Build $(REFINED_BIN) from $(REFINED_SRC) (default)"
	@echo "  run            Build and run in foreground (Ctrl+C to stop)"
	@echo "  run-bg         Build and run in background, logging to $(LOG_FILE)"
	@echo "  bench          Build and run with BENCH=1 (per-camera FPS, Azure off); TEGRASTATS=1 also logs tegrastats"
	@echo "  bench-nobgr    Same as bench plus BENCH_NOBGR=1 (experiment: no tiler/OSD/BGR, detections off)"
	@echo "  logs / stop    Follow the log / kill the background run"
	@echo "  run-rtsp       Render and run deepstream-app with RTSP output (default port 8554; view: ffplay rtsp://JETSON_IP:8554/ds-test)"
	@echo "  render-rtsp    Render build/rtsp/ only (no DeepStream needed; works on macOS)"
	@echo "  test-buzzer    Buzzer unit tests, then the Nano check (BUZZER_ENABLED=1 required; listen for 3 patterns)"
	@echo "  test-align     Build and run ALIGN_MODE=1: captures tile/Azure crops and mosaic_roi.jpg into align/, then exits"
	@echo "Variables: DS_ROOT=$(DS_ROOT) CUDA_ROOT=$(CUDA_ROOT) CXX=$(CXX) CXXSTD=$(CXXSTD)"

-include $(REFINED_OBJ:.o=.d)
