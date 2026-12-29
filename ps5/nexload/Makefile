# TTPC-PS5 nexload payload (ps5-payload-sdk ELF). Build:
#   ttpc-ps5/scripts/sdk-build.sh make -C ps5/nexload
PS5_PAYLOAD_SDK ?= /opt/ps5-payload-sdk
CC      := $(PS5_PAYLOAD_SDK)/bin/prospero-clang
OUT_DIR ?= ../../dist
ELF     := nexload.elf

all: $(OUT_DIR)/$(ELF)

$(OUT_DIR)/$(ELF): main.c
	@mkdir -p $(OUT_DIR)
	$(CC) -O2 -Wall -Wextra -o $@ $^

clean:
	rm -f $(OUT_DIR)/$(ELF)
