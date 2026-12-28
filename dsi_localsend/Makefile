BLOCKSDS ?= /opt/blocksds/core
BLOCKSDSEXT ?= /opt/blocksds/external
NAME := DSiLink-LocalSend-HTTP
GAME_ICON := icon.gif
GAME_TITLE := DSi Link LocalSend
GAME_SUBTITLE := HTTP / touch gallery
GAME_AUTHOR := DSi Link contributors
ARM7ELF := arm7/build/arm7.elf
CFLAGS += -fwrapv
LIBS := -ldswifi9 -lnds9 -lmbedcrypto
LIBDIRS := $(BLOCKSDS)/libs/dswifi $(BLOCKSDS)/libs/libnds $(BLOCKSDSEXT)/mbedtls
override SOURCES_C := $(sort $(wildcard source/*.c source/vendor/*.c))
include $(BLOCKSDS)/sys/default_makefiles/rom_arm9/Makefile

$(ROM): $(ARM7ELF)
$(ARM7ELF): arm7/source/main.c source/power_protocol.h arm7/Makefile
	$(MAKE) -C arm7
.PHONY: clean-arm7
clean: clean-arm7
clean-arm7:
	$(MAKE) -C arm7 clean
