BLOCKSDS ?= /opt/blocksds/core
BLOCKSDSEXT ?= /opt/blocksds/external
NAME := DSiLink-TLS-Lab
GAME_ICON := icon.gif
GAME_TITLE := DSi Link TLS Lab
GAME_SUBTITLE := Weak RNG - lab only
GAME_AUTHOR := DSi Link contributors
ARM7ELF := $(BLOCKSDS)/sys/arm7/main_core/arm7_dswifi.elf
LIBS := -ldswifi9 -lnds9 -lmbedtls -lmbedx509 -lmbedcrypto
LIBDIRS := $(BLOCKSDS)/libs/dswifi $(BLOCKSDS)/libs/libnds $(BLOCKSDSEXT)/mbedtls
override SOURCES_C := $(sort $(wildcard source/*.c))
include $(BLOCKSDS)/sys/default_makefiles/rom_arm9/Makefile
