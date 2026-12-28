# SPDX-License-Identifier: MIT
BLOCKSDS ?= /opt/blocksds/core
WONDERFUL_TOOLCHAIN ?= /opt/wonderful
ARM_NONE_EABI_PATH ?= $(WONDERFUL_TOOLCHAIN)/toolchain/gcc-arm-none-eabi/bin/
CC := $(ARM_NONE_EABI_PATH)arm-none-eabi-gcc
ARCH := -mthumb -mcpu=arm7tdmi
SPECS := $(BLOCKSDS)/sys/crts/ds_arm7.specs
INCLUDES := -I../source -I$(BLOCKSDS)/libs/libnds/include -I$(BLOCKSDS)/libs/dswifi/include
LIBS := -L$(BLOCKSDS)/libs/libnds/lib -L$(BLOCKSDS)/libs/dswifi/lib -Wl,--start-group -lnds7 -ldswifi7 -lc -Wl,--end-group
.PHONY: all clean
all: build/arm7.elf
build/main.o: source/main.c ../source/power_protocol.h Makefile
	@mkdir -p build
	$(CC) $(ARCH) -O2 -Wall -D__NDS__ -D__BLOCKSDS__ -DARM7 $(INCLUDES) -ffunction-sections -fdata-sections -specs=$(SPECS) -c $< -o $@
build/arm7.elf: build/main.o
	$(CC) $(ARCH) -specs=$(SPECS) -Wl,-Map,build/arm7.map -o $@ $< $(LIBS)
clean:
	rm -rf build
