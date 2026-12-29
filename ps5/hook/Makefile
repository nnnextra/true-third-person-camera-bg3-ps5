# TTPC-PS5 hook test plugin (ps5-payload-sdk ELF). Build:
#   ttpc-ps5/scripts/sdk-build.sh make -C ps5/hook
PS5_PAYLOAD_SDK ?= /opt/ps5-payload-sdk
CC      := $(PS5_PAYLOAD_SDK)/bin/prospero-clang
OUT_DIR ?= ../../dist
ELF     := ttpc_hook.elf

all: $(OUT_DIR)/$(ELF)

$(OUT_DIR)/$(ELF): main.c
	@mkdir -p $(OUT_DIR)
	$(CC) -O2 -Wall -Wextra -o $@ $^

clean:
	rm -f $(OUT_DIR)/$(ELF)
