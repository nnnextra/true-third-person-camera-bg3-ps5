# TTPC-PS5 ShellUI host loader: ps5-new-overlay / John Tornblom loader sources (GPL-3.0)
# embedding our overlay payload ELF (bin/overlay_payload.elf).
PS5_PAYLOAD_SDK ?= /opt/ps5-payload-sdk
CC := $(PS5_PAYLOAD_SDK)/bin/prospero-clang
BIN_DIR := bin
LOADER_ELF := $(BIN_DIR)/ttpc_overlay_host.elf
LOADER_CFLAGS := -target x86_64-sie-ps5 -O2 -Wall -Wno-unused-function -Iloader -Icommon
LOADER_SRCS := loader/main.c loader/proc.c loader/ucred.c loader/injector.c loader/pt.c loader/elfldr.c loader/notify.c loader/loader_log.c loader/embedded_payload.S

all: $(LOADER_ELF)
$(LOADER_ELF): $(LOADER_SRCS) bin/overlay_payload.elf
	$(CC) $(LOADER_CFLAGS) $(LOADER_SRCS) -lkernel_sys -o $@
clean:
	rm -f $(LOADER_ELF)
