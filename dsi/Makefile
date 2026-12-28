BLOCKSDS ?= /opt/blocksds/core
BLOCKSDSEXT ?= /opt/blocksds/external
NAME := DSiLink
GAME_ICON := icon.gif
GAME_TITLE := DSi Link
GAME_SUBTITLE := Isolated LAN test
GAME_AUTHOR := DSi Link contributors
ARM7ELF := $(BLOCKSDS)/sys/arm7/main_core/arm7_dswifi.elf
LIBS := -ldswifi9 -lnds9 -lmbedcrypto
LIBDIRS := $(BLOCKSDS)/libs/dswifi $(BLOCKSDS)/libs/libnds $(BLOCKSDSEXT)/mbedtls
# Stabilize ARM object order across filesystems.
override SOURCES_C := $(sort $(wildcard source/*.c))
include $(BLOCKSDS)/sys/default_makefiles/rom_arm9/Makefile
