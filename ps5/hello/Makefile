# Build the TTPC-PS5 hello plugin (hello.prx) with the ps5-payload-sdk.
# Run inside the SDK container:
#   ttpc-ps5/scripts/sdk-build.sh make -C ps5/hello
PS5_PAYLOAD_SDK ?= /opt/ps5-payload-sdk
include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk

OUT_DIR ?= ../../dist
PRX     := hello.prx

CFLAGS  := -O2 -Wall -Wextra -Werror -fPIC -fno-exceptions -fno-rtti
# -shared  : ET_DYN "raw PRX" (required by ploader's PPSA manual mapper; it rejects ET_EXEC)
# --hash-style=both : provide DT_HASH in addition to DT_GNU_HASH
# no TLS / no C++ runtime / no crt1.o (see prospero-clang: -shared drops crt1.o)
LDFLAGS := -shared -Wl,--hash-style=both -Wl,-soname,$(PRX) -Wl,-z,noexecstack

all: $(OUT_DIR)/$(PRX)

$(OUT_DIR)/$(PRX): main.c
	@mkdir -p $(OUT_DIR)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^
	@echo "--- ELF summary ---"
	@readelf -h $@ | grep -E "Type:|Machine:|Entry"
	@echo "--- exported module_start NID (BaOKcng8g88) ---"
	@readelf --dyn-syms -W $@ | grep -E "BaOKcng8g88|FUNC" | head -20
	@echo "--- program headers (must have no TLS) ---"
	@readelf -l -W $@ | grep -E "TLS|LOAD|DYNAMIC" || true

clean:
	rm -f $(OUT_DIR)/$(PRX)
