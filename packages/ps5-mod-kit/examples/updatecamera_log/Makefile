# ps5-mod-kit minimal example plugin. Build from the repo root in the SDK container:
#   ./scripts/sdk-build.sh make -C packages/ps5-mod-kit/examples/updatecamera_log
PS5_PAYLOAD_SDK ?= /opt/ps5-payload-sdk
CC      := $(PS5_PAYLOAD_SDK)/bin/prospero-clang
HERE    := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
ROOT    := $(abspath $(HERE)../../../..)
OUT_DIR ?= $(HERE)out
ELF     := example_updatecamera.elf
INC     := -I$(ROOT)/packages/ps5-mod-kit/include -I$(ROOT)/packages/bg3-ps5-camera/include

all: $(OUT_DIR)/$(ELF)
$(OUT_DIR)/$(ELF): main.cpp $(ROOT)/packages/ps5-mod-kit/include/ps5kit_hook.h $(ROOT)/packages/ps5-mod-kit/include/ps5kit_mem.h $(ROOT)/packages/bg3-ps5-camera/include/bg3ps5_camera.h
	@mkdir -p $(OUT_DIR)
	$(CC) -O2 -Wall -Wextra -std=c++17 $(INC) -o $@ main.cpp
clean:
	rm -f $(OUT_DIR)/$(ELF)
