# TTPC-PS5 autoload watcher payload (GPL-3.0-or-later).
# Runs as a background nexHEN payload; loads the plugin into PPSA14002 via nexHEN IPC at game start.
# Build: scripts/sdk-build.sh make -C ps5/ttpc_watch
PS5_PAYLOAD_SDK ?= /opt/ps5-payload-sdk
CC := $(PS5_PAYLOAD_SDK)/bin/prospero-clang
OUT_DIR ?= ../../dist
ELF := $(OUT_DIR)/ttpc_watch.elf

all: $(ELF)

$(ELF): main.c
	@mkdir -p $(OUT_DIR)
	$(CC) -target x86_64-sie-ps5 -O2 -Wall -Wextra -o $@ main.c -lkernel_sys

clean:
	rm -f $(ELF)
