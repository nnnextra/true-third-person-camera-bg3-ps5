PS5_PAYLOAD_SDK ?= /opt/ps5-payload-sdk
CC := $(PS5_PAYLOAD_SDK)/bin/prospero-clang
OUT_DIR ?= ../../dist
all: $(OUT_DIR)/fswprobe.elf
$(OUT_DIR)/fswprobe.elf: main.c
	@mkdir -p $(OUT_DIR)
	$(CC) -O2 -o $@ main.c
clean:
	rm -f $(OUT_DIR)/fswprobe.elf
