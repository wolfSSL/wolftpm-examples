# Makefile - Raspberry Pi EL2 monitor, stage-2 experiment (no TPM)
#
# Builds the bare-metal EL2 monitor and, with KERNEL=<Linux Image or .gz>,
# the kernel= file the EEPROM bootloader loads: the monitor padded to
# MONITOR_SIZE with the Linux Image after it. Uses the aarch64-none-elf GCC
# toolchain (14.3 verified).
#
# Copyright (C) 2006-2026 wolfSSL Inc. GPLv3+ (see source headers).

CROSS_COMPILE ?= aarch64-none-elf-
CC      = $(CROSS_COMPILE)gcc
OBJCOPY = $(CROSS_COMPILE)objcopy
SIZE    = $(CROSS_COMPILE)size
DTC    ?= dtc

PLATFORM  ?= cm5
ifeq ($(PLATFORM),cm5)
SOC        = bcm2712
CPUFLAGS   = -mcpu=cortex-a76
else ifeq ($(PLATFORM),cm4)
SOC        = bcm2711
CPUFLAGS   = -mcpu=cortex-a72
else
$(error unknown PLATFORM=$(PLATFORM))
endif
COMMON_DIR = ../common
SOC_DIR    = ../soc/$(SOC)
HOST_DIR   = ../../host
LINUX_DIR  = ../../linux
TARGET     = fwtpm-$(PLATFORM)-hello
OVERLAY    = fwtpm-$(PLATFORM).dtbo

# Must match the reserved-memory node in $(LINUX_DIR)/fwtpm-$(PLATFORM)-overlay.dts.
MONITOR_SIZE ?= 0x400000

# No FP/SIMD in the monitor: the payload's vector registers are never saved.
# Strict alignment because the first code runs with the MMU off.
ARCHFLAGS = $(CPUFLAGS) -mgeneral-regs-only -mstrict-align \
            -mno-outline-atomics
OPT      ?= -O2

CFLAGS  = $(ARCHFLAGS) $(OPT) -g3 -MMD -MP -ffunction-sections -fdata-sections \
          -ffreestanding -fno-tree-loop-distribute-patterns -Wall -Wextra \
          -DMONITOR_SIZE=$(MONITOR_SIZE) -I. -I$(COMMON_DIR) -I$(SOC_DIR) \
          $(EXTRA_CFLAGS)
ASFLAGS = $(ARCHFLAGS) -DMONITOR_SIZE=$(MONITOR_SIZE) -I$(COMMON_DIR) -I$(SOC_DIR)
LDSCRIPT = $(COMMON_DIR)/el2.ld
LDFLAGS = $(ARCHFLAGS) -T $(LDSCRIPT) -nostdlib -static \
          -Wl,--defsym=MONITOR_SIZE=$(MONITOR_SIZE) -Wl,--build-id=none \
           -Wl,--no-warn-rwx-segments \
          -Wl,-z,max-page-size=4096 -Wl,--gc-sections -Wl,-Map=$(TARGET).map

APP_SRCS = main.c $(COMMON_DIR)/el2.c $(COMMON_DIR)/fdt.c \
           $(COMMON_DIR)/uart.c $(COMMON_DIR)/ramrange.c $(COMMON_DIR)/mmio.c \
           $(SOC_DIR)/smp.c
ASM_SRCS = $(COMMON_DIR)/startup.S

BUILD    = build/$(PLATFORM)
APP_OBJS = $(patsubst %.c,$(BUILD)/%.o,$(notdir $(APP_SRCS))) \
           $(patsubst %.S,$(BUILD)/%.o,$(notdir $(ASM_SRCS)))

VPATH = $(COMMON_DIR):$(SOC_DIR)

all: $(TARGET).elf $(TARGET).bin $(OVERLAY)
	$(SIZE) $(TARGET).elf

$(BUILD)/%.o: %.c | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@
$(BUILD)/%.o: %.S | $(BUILD)
	$(CC) $(ASFLAGS) -c $< -o $@

$(BUILD):
	mkdir -p $@

# Rewritten only when the options change, which then rebuilds everything.
CONFIG_STAMP = $(BUILD)/config.stamp
STAMP_TEXT   = $(MONITOR_SIZE) $(OPT) $(EXTRA_CFLAGS)
$(CONFIG_STAMP): FORCE | $(BUILD)
	@echo '$(STAMP_TEXT)' | cmp -s - $@ || echo '$(STAMP_TEXT)' > $@
$(APP_OBJS) $(OVERLAY): $(CONFIG_STAMP)

$(TARGET).elf: $(APP_OBJS) $(LDSCRIPT)
	$(CC) $(LDFLAGS) $(APP_OBJS) -lgcc -o $@

$(TARGET).bin: $(TARGET).elf
	$(OBJCOPY) -O binary $< $@

$(OVERLAY): $(LINUX_DIR)/fwtpm-$(PLATFORM)-overlay.dts
	$(CC) -E -P -x assembler-with-cpp -DMONITOR_SIZE=$(MONITOR_SIZE) $< | \
	    $(DTC) -q -@ -I dts -O dtb -o $@ -

image: $(TARGET).img $(OVERLAY)

$(TARGET).img: $(TARGET).bin $(KERNEL)
	@test -n "$(KERNEL)" || { echo "set KERNEL=<Linux Image or Image.gz>"; exit 1; }
	python3 $(HOST_DIR)/mkimage.py --monitor-size $(MONITOR_SIZE) \
	    $(TARGET).bin $(KERNEL) $@

clean:
	rm -rf build $(TARGET).elf $(TARGET).bin $(TARGET).map $(TARGET).img \
	    $(OVERLAY)

-include $(APP_OBJS:.o=.d)

.PHONY: all image clean FORCE
