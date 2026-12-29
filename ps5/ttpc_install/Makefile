# TTPC-PS5 one-file installer payload (GPL-3.0-or-later).
# Embeds the built plugin, the ShellUI overlay payload, rows.json and the presets.
# Build: scripts/sdk-build.sh make -C ps5/ttpc_install
# (needs dist/ttpc.elf from ps5/ttpc and packages/shellui-mod-menu/overlay/bin/ttpc_overlay_payload.elf).
PS5_PAYLOAD_SDK ?= /opt/ps5-payload-sdk
CC := $(PS5_PAYLOAD_SDK)/bin/prospero-clang
OUT_DIR ?= ../../dist
ELF := $(OUT_DIR)/ttpc_install.elf

HL := ../../packages/shellui-mod-menu/host_loader
PAYLOAD := ../../packages/shellui-mod-menu/overlay/bin/ttpc_overlay_payload.elf
ROWS := ../../packages/shellui-mod-menu/overlay/rows.json
PLUGIN := $(OUT_DIR)/ttpc.elf
WATCH := $(OUT_DIR)/ttpc_watch.elf
PRESETS := $(wildcard ../../presets/*.json)

CFLAGS := -target x86_64-sie-ps5 -O2 -Wall -Wextra -Wno-unused-function -I$(HL)/loader -I$(HL)/common
SRCS := main.c install_log.c autoload_ini.c embedded.S \
        $(HL)/loader/proc.c $(HL)/loader/ucred.c $(HL)/loader/injector.c \
        $(HL)/loader/pt.c $(HL)/loader/elfldr.c $(HL)/loader/notify.c

all: $(ELF)

$(ELF): $(SRCS) $(PLUGIN) $(WATCH) $(PAYLOAD) $(ROWS) $(PRESETS)
	@mkdir -p $(OUT_DIR)
	$(CC) $(CFLAGS) -o $@ $(SRCS) -lkernel_sys

clean:
	rm -f $(ELF)
