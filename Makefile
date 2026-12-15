# Build for the EPP DeepStream application (target: Jetson aarch64, DeepStream 7.0).
#
# Targets:
#   make / make all   Build bin/techint_app and bin/techint_test_video
#   make app          Build bin/techint_app only (2 RTSP cameras)
#   make test_video   Build bin/techint_test_video only (video file input)
#   make libs         Rebuild the custom parser libs IN PLACE (overwrites tracked .so files)
#   make clean        Remove bin/ and build/ (objects, dependency files, binaries)
#   make clean-libs   Remove the parser .so files (tracked in git; restore with git restore)
#   make help         List targets
#
# Overrides (command line or environment):
#   make DS_ROOT=/path/to/deepstream CUDA_ROOT=/path/to/cuda
#
# Not compiled on macOS: the real build needs DeepStream, CUDA and GStreamer dev
# headers. On macOS only `make -n` (dry run) is meaningful.

DS_ROOT   ?= /opt/nvidia/deepstream/deepstream
CUDA_ROOT ?= /usr/local/cuda
CXX       ?= g++
CXXSTD    ?= c++11
CXXFLAGS  ?= -O2 -Wall -Wno-deprecated-declarations

DS_INC    := -I$(DS_ROOT)/sources/includes -I$(CUDA_ROOT)/include
DS_LIBDIR := $(DS_ROOT)/lib

# GStreamer and GLib come from pkg-config (empty if pkg-config or the .pc files are missing).
PKG_CFLAGS := $(shell pkg-config --cflags gstreamer-1.0 glib-2.0 2>/dev/null)
PKG_LIBS   := $(shell pkg-config --libs gstreamer-1.0 glib-2.0 2>/dev/null)

APP_BIN  := bin/techint_app
TEST_BIN := bin/techint_test_video
APP_OBJ  := build/main.o
TEST_OBJ := build/main_test_video.o
HDRS     := $(wildcard src/*.hpp)

PARSER_CASCOS := custom/impl_cascos/libnvdsinfer_custom_impl_cascos.so
PARSER_VEST   := custom/impl_vest/libnvdsinfer_custom_impl_vest.so
PARSER_YOLOV8 := custom/impl_yolov8_80clases/libnvdsinfer_custom_yolov8_80clases.so
PARSER_LIBS   := $(PARSER_CASCOS) $(PARSER_VEST) $(PARSER_YOLOV8)

APP_LDLIBS := $(PKG_LIBS) \
	-L$(DS_LIBDIR) -lnvdsgst_meta -lnvds_meta -lnvbufsurface -lnvbufsurftransform \
	-L$(CUDA_ROOT)/lib64 -lcudart \
	-ljpeg -lcurl -lssl -lcrypto
APP_LDFLAGS := -Wl,-rpath,$(DS_LIBDIR) -Wl,-rpath,$(CUDA_ROOT)/lib64

.PHONY: all app test_video libs clean clean-libs help

all: app test_video

app: $(APP_BIN)

test_video: $(TEST_BIN)

$(APP_BIN): $(APP_OBJ) | bin
	$(CXX) -o $@ $^ $(APP_LDFLAGS) $(APP_LDLIBS)

$(TEST_BIN): $(TEST_OBJ) | bin
	$(CXX) -o $@ $^ $(APP_LDFLAGS) $(APP_LDLIBS)

build/%.o: src/%.cpp $(HDRS) | build
	$(CXX) $(CXXFLAGS) -std=$(CXXSTD) $(DS_INC) $(PKG_CFLAGS) -MMD -MP -c -o $@ $<

# Parser libs: each is a single translation unit linked as a plugin (no extra link deps).
libs: $(PARSER_LIBS)

$(PARSER_CASCOS): custom/impl_cascos/nvdsparsebbox_Yolo.cpp
	$(CXX) -shared -fPIC -Wall -std=$(CXXSTD) $(DS_INC) -o $@ $<

$(PARSER_VEST): custom/impl_vest/nvdsparsebbox_Yolo.cpp
	$(CXX) -shared -fPIC -Wall -std=$(CXXSTD) $(DS_INC) -o $@ $<

$(PARSER_YOLOV8): custom/impl_yolov8_80clases/nvdsinfer_custom_yolov8_80clases.cpp
	$(CXX) -shared -fPIC -Wall -std=$(CXXSTD) $(DS_INC) -o $@ $<

bin build:
	mkdir -p $@

clean:
	rm -rf bin build

clean-libs:
	rm -f $(PARSER_LIBS)

help:
	@echo "EPP DeepStream app - make targets:"
	@echo "  all          Build app and test_video (default)"
	@echo "  app          Build $(APP_BIN) (RTSP cameras)"
	@echo "  test_video   Build $(TEST_BIN) (video file input)"
	@echo "  libs         Rebuild custom parser libs in place (overwrites tracked .so)"
	@echo "  clean        Remove bin/ and build/"
	@echo "  clean-libs   Remove parser .so files (tracked in git)"
	@echo "  help         Show this help"
	@echo ""
	@echo "Variables: DS_ROOT=$(DS_ROOT) CUDA_ROOT=$(CUDA_ROOT) CXX=$(CXX) CXXSTD=$(CXXSTD)"

-include $(APP_OBJ:.o=.d) $(TEST_OBJ:.o=.d)
