# Renesas Starter Kit+ for RX65N-2MB / GCC for Renesas RX / FreeRTOS / TinyUSB
TARGET := host_demo
BUILD  := build

# 別の場所のGCCを使う場合: make RX_GCC_DIR=/path/to/rx-elf (local.mkにも書ける)
-include local.mk
RX_GCC_DIR ?= $(HOME)/.local/share/renesas/e2_studio/toolchains/gcc-14.2.0.202511-GNURX-ELF/gcc_14.2.0.202511_rx_elf
PREFIX := $(RX_GCC_DIR)/bin/rx-elf-
CC     := $(PREFIX)gcc
GDB    := $(PREFIX)gdb

KERNEL := third_party/FreeRTOS-Kernel
PORT   := $(KERNEL)/portable/GCC/RX600v2
vpath %.c src $(KERNEL) $(PORT)
vpath %.S src

SRCS := $(wildcard src/*.c) $(wildcard src/*.S) $(wildcard $(KERNEL)/*.c) $(PORT)/port.c
OBJS := $(patsubst %,$(BUILD)/%.o,$(notdir $(SRCS)))

# TinyUSB (usb/third_party/tinyusb: 5つのプロジェクトで共有。変更しない)
TUSB      := ../third_party/tinyusb/src
TUSB_SRCS := tusb.c common/tusb_fifo.c host/usbh.c host/hub.c class/hid/hid_host.c class/msc/msc_host.c \
             portable/renesas/rusb2/hcd_rusb2.c portable/renesas/rusb2/rusb2_common.c
OBJS      += $(patsubst %,$(BUILD)/tusb/%.o,$(TUSB_SRCS))

ARCH    := -misa=v2 -mlittle-endian-data
OPT     ?= -Og
CFLAGS  := $(ARCH) $(OPT) -g3 -std=gnu11 -ffunction-sections -fdata-sections \
           -Wall -Wextra -Werror=implicit-function-declaration -Iinclude -I$(KERNEL)/include -I$(PORT) -I$(TUSB) -MMD -MP
LDFLAGS := $(ARCH) -nostartfiles -T linker/r5f565ne.ld -Wl,--gc-sections \
           -Wl,-Map,$(BUILD)/$(TARGET).map -Wl,--print-memory-usage

ELF := $(BUILD)/$(TARGET).elf
MOT := $(BUILD)/$(TARGET).mot

.PHONY: all clean sim sim-accept test-sim debugger flash run test-hw
all: $(ELF) $(MOT)

$(ELF): $(OBJS) linker/r5f565ne.ld
	$(CC) $(LDFLAGS) $(OBJS) -o $@
	$(PREFIX)size $@

$(MOT): $(ELF)
	$(PREFIX)objcopy -O srec --srec-forceS3 $< $@

$(BUILD)/tusb/%.c.o: $(TUSB)/%.c Makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/%.c.o: %.c Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/%.S.o: %.S Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD):
	mkdir -p $@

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

clean:
	rm -rf $(BUILD)

-include $(OBJS:.o=.d)
