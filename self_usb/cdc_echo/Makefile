# Renesas Starter Kit+ for RX65N-2MB / GCC for Renesas RX / FreeRTOS / 自作USBライブラリ
TARGET := cdc_echo
BUILD  := build

# 別の場所のGCCを使う場合: make RX_GCC_DIR=/path/to/rx-elf (local.mkにも書ける)
-include local.mk
RX_GCC_DIR ?= $(HOME)/.local/share/renesas/e2_studio/toolchains/gcc-14.2.0.202511-GNURX-ELF/gcc_14.2.0.202511_rx_elf
PREFIX := $(RX_GCC_DIR)/bin/rx-elf-
CC     := $(PREFIX)gcc
HOST_CC ?= gcc
GDB    := $(PREFIX)gdb

# 使うライブラリのファイル。別の場所のものを使うなら、local.mkにLIB := 場所 と書く
LIB      ?= ../lib
LIB_SRCS := usb_hw.c usb_device.c usb_cdc.c usb_rtos.c
KERNEL ?= ../third_party/FreeRTOS-Kernel
PORT   := $(KERNEL)/portable/GCC/RX600v2
vpath %.c src $(LIB) $(KERNEL) $(PORT)
vpath %.S src

SRCS := $(wildcard src/*.c) $(wildcard $(addprefix $(LIB)/,$(LIB_SRCS))) $(wildcard src/*.S) $(wildcard $(KERNEL)/*.c) $(PORT)/port.c
OBJS := $(patsubst %,$(BUILD)/%.o,$(notdir $(SRCS)))

ARCH    := -misa=v2 -mlittle-endian-data
OPT     ?= -Og
CFLAGS  := $(ARCH) $(OPT) -g3 -std=gnu11 -ffunction-sections -fdata-sections \
           -Wall -Wextra -Werror=implicit-function-declaration -Iinclude -I$(LIB) -I$(KERNEL)/include -I$(PORT) -MMD -MP
LDFLAGS := $(ARCH) -nostartfiles -T linker/r5f565ne.ld -Wl,--gc-sections \
           -Wl,-Map,$(BUILD)/$(TARGET).map -Wl,--print-memory-usage

ELF := $(BUILD)/$(TARGET).elf
MOT := $(BUILD)/$(TARGET).mot

.PHONY: all clean test-host sim sim-accept test-sim debugger flash run test-hw test-hw-ext
all: $(ELF) $(MOT)

$(ELF): $(OBJS) linker/r5f565ne.ld
	$(CC) $(LDFLAGS) $(OBJS) -o $@
	$(PREFIX)size $@

$(MOT): $(ELF)
	$(PREFIX)objcopy -O srec --srec-forceS3 $< $@

$(BUILD)/%.c.o: %.c Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/%.S.o: %.S Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD):
	mkdir -p $@

test-host:            ## 実機なし: ライブラリのうち回路に触らない部分を、PC用にビルドして検証
	@mkdir -p $(BUILD)
	$(HOST_CC) -std=gnu11 -g -Wall -Wextra -fsanitize=address,undefined -Iinclude -I$(LIB) \
	    tests/host_test.c $(LIB)/usb_device.c $(LIB)/usb_cdc.c src/usb_descriptors.c -o $(BUILD)/host_test
	$(BUILD)/host_test

SIM := GDB=$(GDB) OBJDUMP=$(PREFIX)objdump scripts/sim.sh

sim: $(ELF)           ## 実機なし: LEDとシリアルの動きを時系列で表示
	@$(SIM) show $(ELF)

test-sim: $(ELF)      ## 実機なし: 動きがtests/sim.expectedと同じか検証
	@$(SIM) test $(ELF)

sim-accept: $(ELF)    ## 今の動きを新しい期待値として保存
	@$(SIM) accept $(ELF)

debugger:             ## E2 Lite用GDBサーバーをtools/へ展開
	scripts/setup_debugger.sh

flash: $(ELF)         ## 実機へ書き込むだけ
	python3 scripts/hw.py flash $(GDB) $(ELF)

run: $(ELF)           ## 実機へ書き込み、Ctrl+Cまで動かし続ける
	python3 scripts/hw.py run $(GDB) $(ELF)

test-hw: $(ELF)       ## 実機へ書き込み、動作を自動検証
	python3 scripts/hw.py test $(GDB) $(ELF)

test-hw-ext: $(ELF)   ## 実機へ書き込み、休止と復帰、PCを起こす機能、停止 (STALL) を検証。先にsudo scripts/install_udev_test.sh
	python3 scripts/hw_ext.py $(GDB) $(ELF)

clean:
	rm -rf $(BUILD)

-include $(OBJS:.o=.d)
