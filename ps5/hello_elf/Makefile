# TTPC-PS5 hello plugin — plain ELF flavour (ps5-payload-sdk payload).
# Build inside the SDK container:
#   ttpc-ps5/scripts/sdk-build.sh make -C ps5/hello_elf
# Output: ../../dist/ttpc_hello.elf
PS5_PAYLOAD_SDK ?= /opt/ps5-payload-sdk

CC      := $(PS5_PAYLOAD_SDK)/bin/prospero-clang
OUT_DIR ?= ../../dist
ELF     := ttpc_hello.elf

all: $(OUT_DIR)/$(ELF)

$(OUT_DIR)/$(ELF): main.c
	@mkdir -p $(OUT_DIR)
	$(CC) -O2 -Wall -Wextra -o $@ $^
	@echo "--- ELF summary ---"
	@readelf -h $@ | grep -E "Type:|Machine:|Entry"

clean:
	rm -f $(OUT_DIR)/$(ELF)
