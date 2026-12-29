# TTPC compact ShellUI overlay payload - reference build (ps5-payload-sdk, clang-18).
# The ShellUI injector / HEN glue (see README.md) embeds bin/ttpc_overlay_payload.elf and provides
# the ttpcov_host_* strong symbols (Mono resolver, pad read, pad capture lease).
ifndef PS5_PAYLOAD_SDK
  ifneq ($(wildcard $(HOME)/ps5-payload-sdk/toolchain/prospero.mk),)
    PS5_PAYLOAD_SDK := $(HOME)/ps5-payload-sdk
  else
    PS5_PAYLOAD_SDK ?= /opt/ps5-payload-sdk
  endif
endif
ifneq ($(wildcard $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk),)
include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk
endif

CXX ?= clang++
CXXFLAGS ?= -target x86_64-sie-ps5 -march=znver2 -fPIC -fPIE -O2 -std=c++17 -Wall -Wextra \
            -Wno-unused-parameter -I.
# Note: this reference needs a ps5-payload-sdk build with libc++ (e.g. the v0.43 release zip);
# the pinned Docker SDK image (C headers only) cannot compile <map>/<string>/<vector>.
# v0.43 SDK's crt1.o/libkernel lack kernel_dynlib_handle/dlsym; the pinned SDK's crt1.o exports them.
# Link it with --allow-multiple-definition (our _start in main.cpp stays first) while compiling with v0.43 libc++.
KERNEL_LIB ?= /opt/ps5-payload-sdk/target/lib/crt1.o
LDFLAGS ?= -nostartfiles -e _start -Wl,--allow-multiple-definition $(KERNEL_LIB)
BIN := bin
PAYLOAD := $(BIN)/ttpc_overlay_payload.elf
SRCS := main.cpp pui_overlay.cpp overlay_model.cpp host_glue_ps5.cpp

.PHONY: all clean host-test
all: $(PAYLOAD)

$(BIN):
	mkdir -p $(BIN)

$(PAYLOAD): $(SRCS) overlay_model.h pui_overlay.h host_glue.h rows.json | $(BIN)
	$(CXX) $(CXXFLAGS) $(SRCS) $(LDFLAGS) -o $@

host-test:
	$(CXX) -std=c++17 -Wall -Wextra -I. tests/test_model.cpp overlay_model.cpp -o /tmp/ttpcov_test_model
	/tmp/ttpcov_test_model

clean:
	rm -rf $(BIN)
