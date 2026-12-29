# TTPC-PS5 native ELF plugin. Build:
#   ttpc-ps5/scripts/sdk-build.sh make -C ps5/ttpc
PS5_PAYLOAD_SDK ?= /opt/ps5-payload-sdk
CC      := $(PS5_PAYLOAD_SDK)/bin/prospero-clang
OUT_DIR ?= ../../dist
ELF     := ttpc.elf

all: $(OUT_DIR)/$(ELF)

$(OUT_DIR)/$(ELF): main.cpp ../../core/camera_math.h
	@mkdir -p $(OUT_DIR)
	$(CC) -O2 -Wall -Wextra -std=c++17 -o $@ main.cpp

clean:
	rm -f $(OUT_DIR)/$(ELF)
