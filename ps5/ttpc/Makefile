# TTPC-PS5 native ELF plugin. Build:
#   ttpc-ps5/scripts/sdk-build.sh make -C ps5/ttpc
PS5_PAYLOAD_SDK ?= /opt/ps5-payload-sdk
CC      := $(PS5_PAYLOAD_SDK)/bin/prospero-clang
OUT_DIR ?= ../../dist
ELF     := ttpc.elf

all: $(OUT_DIR)/$(ELF)

PKG_INC := -I../../packages/ps5-mod-kit/include -I../../packages/bg3-ps5-camera/include
CAM_SRC := ../../packages/bg3-ps5-camera/src/bg3ps5_camera.cpp
$(OUT_DIR)/$(ELF): main.cpp ../../core/camera_math.h $(CAM_SRC) ../../packages/bg3-ps5-camera/include/bg3ps5_camera.h ../../packages/ps5-mod-kit/include/ps5kit_mem.h ../../packages/ps5-mod-kit/include/ps5kit_hook.h
	@mkdir -p $(OUT_DIR)
	$(CC) -O2 -Wall -Wextra -std=c++17 $(PKG_INC) -o $@ main.cpp $(CAM_SRC)

clean:
	rm -f $(OUT_DIR)/$(ELF)
