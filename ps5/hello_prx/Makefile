# TTPC-PS5 hello plugin (FSELF PRX for nexHEN / game-loader style injection)
# Adapted from OnionHEN examples/sprx_hello (GPL-3.0, OnionHEN Contributors).
#
# Build inside the container:
#   ttpc-ps5/scripts/sdk-build.sh make -C ps5/hello_prx
# Output:
#   ../../dist/ttpc_hello.prx   (FSELF PRX - what nexHEN / tools expect)
#   build/ttpc_hello.oelf       (raw PS5 ET_SCE_DYNAMIC ELF, before FSELF wrap)

MODULE_NAME ?= ttpc_hello
TARGET      ?= ttpc_hello.prx
BUILD_DIR   ?= build
OUT_DIR     ?= ../../dist

# PT_SCE_MODULE_PARAM SDK metadata. Defaults follow the OnionHEN example (SDK 7.00).
# If the game refuses the module with 0x80020063 (SCE_KERNEL_ERROR_ESDKVERSION),
# override these to match the target game build.
SDK_VER     ?= 0x10590001
PPR_SDK     ?= 0x07000038
SDK_UNK     ?= 0x00000411

# Plain host LLVM (not the ps5-payload-sdk prospero wrapper).
# Make predefines CC=cc, so override only when it came from make's defaults.
ifeq ($(origin CC),default)
CC          := clang-18
endif
ifeq ($(origin LD),default)
LD          := ld.lld-18
endif
PYTHON      ?= python3

CFLAGS := \
	--target=x86_64-pc-freebsd12-elf \
	-fPIC \
	-fvisibility=hidden \
	-ffreestanding \
	-fno-builtin \
	-fno-stack-protector \
	-fno-exceptions \
	-fno-asynchronous-unwind-tables \
	-O2 \
	-Wall -Wextra

STUB_SO  := $(BUILD_DIR)/libkernel.so
OBJS     := $(BUILD_DIR)/crtprx.o $(BUILD_DIR)/main.o
RAW_SO   := $(BUILD_DIR)/$(MODULE_NAME).so
OELF     := $(BUILD_DIR)/$(MODULE_NAME).oelf
OUT_PRX  := $(OUT_DIR)/$(TARGET)

.PHONY: all clean

all: $(OUT_PRX)

$(BUILD_DIR):
	@mkdir -p $(BUILD_DIR)

$(STUB_SO): stubs/libkernel_stub.c | $(BUILD_DIR)
	$(CC) --target=x86_64-pc-freebsd12-elf -fPIC -ffreestanding -fno-builtin -O2 -c $< -o $(BUILD_DIR)/libkernel_stub.o
	$(LD) -shared -soname libkernel.prx -o $@ $(BUILD_DIR)/libkernel_stub.o

$(BUILD_DIR)/%.o: src/%.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(RAW_SO): $(OBJS) $(STUB_SO) prx.ld
	$(LD) -shared -Bsymbolic --hash-style=sysv -z max-page-size=0x4000 \
		--init=_init --fini=_fini \
		-T prx.ld \
		-o $@ $(OBJS) $(STUB_SO)

$(OUT_PRX): $(RAW_SO) tools/elf2ps5prx.py
	@mkdir -p $(OUT_DIR)
	$(PYTHON) tools/elf2ps5prx.py \
		--module-name $(MODULE_NAME) \
		--sdk-ver $(SDK_VER) \
		--ppr-sdk $(PPR_SDK) \
		--sdk-unk $(SDK_UNK) \
		--oelf $(OELF) \
		$(RAW_SO) $@

clean:
	rm -rf $(BUILD_DIR) $(OUT_PRX)
