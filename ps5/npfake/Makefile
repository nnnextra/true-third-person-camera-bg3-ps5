PS5_PAYLOAD_SDK ?= /opt/ps5-payload-sdk
CC := $(PS5_PAYLOAD_SDK)/bin/prospero-clang
OUT_DIR ?= ../../dist
ELF := npfake.elf
all: $(OUT_DIR)/$(ELF)
$(OUT_DIR)/$(ELF): np-fake-signin.c include/auth_dat.h include/config_dat.h hmac_md5.h
	@mkdir -p $(OUT_DIR)
	$(CC) -O2 -DPS5 -o $@ np-fake-signin.c -lSceUserService -lSceRegMgr -lSceSystemService -lkernel
clean:
	rm -f $(OUT_DIR)/$(ELF)
