# Makefile - Raspberry Pi EL2 monitor with the wolfTPM fwTPM
#
# Builds the bare-metal EL2 monitor hosting the wolfTPM firmware TPM and, with
# KERNEL=<Linux Image or .gz>, the kernel= file the EEPROM bootloader loads.
# Requires the wolfSSL and wolfTPM source trees as siblings of
# wolftpm-examples (override with WOLFSSL_DIR=... / WOLFTPM_DIR=...).
# Toolchain: aarch64-none-elf GCC with newlib (14.3 verified).
#
# Copyright (C) 2006-2026 wolfSSL Inc. GPLv3+ (see source headers).

CROSS_COMPILE ?= aarch64-none-elf-
CC      = $(CROSS_COMPILE)gcc
LD      = $(CROSS_COMPILE)ld
OBJCOPY = $(CROSS_COMPILE)objcopy
SIZE    = $(CROSS_COMPILE)size
DTC    ?= dtc

WOLFSSL_DIR ?= ../../../../../wolfssl
WOLFTPM_DIR ?= ../../../../../wolftpm
# PLATFORM=cm5 (default): Compute Module 5, BCM2712
# PLATFORM=cm4: Compute Module 4, BCM2711
PLATFORM    ?= cm5
ifeq ($(PLATFORM),cm5)
SOC          = bcm2712
ARCHFLAGS    = -mcpu=cortex-a76 -mno-outline-atomics
else ifeq ($(PLATFORM),cm4)
SOC          = bcm2711
ARCHFLAGS    = -mcpu=cortex-a72 -mno-outline-atomics
PCIE_GUARD  ?= 0
else
$(error unknown PLATFORM=$(PLATFORM))
endif
COMMON_DIR   = ../common
SOC_DIR      = ../soc/$(SOC)
HOST_DIR     = ../../host
LINUX_DIR    = ../../linux
TARGET       = fwtpm-$(PLATFORM)
OVERLAY      = fwtpm-$(PLATFORM).dtbo

ifneq ($(filter-out clean,$(or $(MAKECMDGOALS),all)),)
ifeq ($(wildcard $(WOLFSSL_DIR)/wolfcrypt/src/aes.c),)
$(error wolfSSL sources not found at WOLFSSL_DIR=$(WOLFSSL_DIR) - set WOLFSSL_DIR to your wolfssl checkout)
endif
ifeq ($(wildcard $(WOLFTPM_DIR)/src/tpm2_packet.c),)
$(error wolfTPM sources not found at WOLFTPM_DIR=$(WOLFTPM_DIR) - set WOLFTPM_DIR to your wolftpm checkout)
endif
ifeq ($(wildcard $(WOLFTPM_DIR)/wolftpm/fwtpm/fwtpm_hvc.h),)
$(error WOLFTPM_DIR=$(WOLFTPM_DIR) has no fwTPM HVC port (wolftpm/fwtpm/fwtpm_hvc.h) - use a wolfTPM that includes it)
endif
endif

# Must match the reserved-memory node in $(LINUX_DIR)/fwtpm-$(PLATFORM)-overlay.dts.
MONITOR_SIZE   ?= 0x400000
EL2_STACK_SIZE ?= 0x10000

# SELFTEST=1 (default) adds a wolfTPM client that runs the boot self-test.
# The client and the fwTPM compile the shared wolfTPM sources differently, so
# the client objects are linked into one relocatable object in which only
# fwtpm_selftest stays global.
SELFTEST ?= 1

# NV=1 (default) keeps the TPM state across reboots, sealed with a key derived
# from the OTP device private key. NV_TEST_KEY=1 falls back to a public test
# key on a board whose OTP key is not programmed: for development only, the
# NV is then not secret. NV=0 builds the volatile TPM.
NV          ?= 1
NV_TEST_KEY ?= 0

# PCIE_GUARD=1 (default) keeps PCIe devices (NVMe, everything on RP1) from
# reaching hidden memory by DMA. Its device tree windows assume a 4 GB module.
PCIE_GUARD  ?= 1

# The world-switch code runs with the MMU off at first and inside traps from
# the payload, whose FP/SIMD registers it must leave alone.
# No loop may become a memset/memcpy call: newlib's use the vector registers.
EL2FLAGS  = -mgeneral-regs-only -mstrict-align \
            -fno-tree-loop-distribute-patterns
OPT      ?= -Os
LAYOUT    = -DMONITOR_SIZE=$(MONITOR_SIZE) -DEL2_STACK_SIZE=$(EL2_STACK_SIZE)

# EXTRA_CFLAGS is for the command line, for example
# EXTRA_CFLAGS=-DFWTPM_SELFTEST_RSA4096 to add RSA-4096 to the self-test.
EXTRA_CFLAGS ?=
ifeq ($(SELFTEST),1)
DEFS += -DFWTPM_SELFTEST
endif
ifeq ($(PCIE_GUARD),1)
DEFS += -DRPI_PCIE_GUARD
endif
ifeq ($(NV),1)
DEFS += -DRPI_NV -DWOLFTPM_FWTPM_HVC
ifeq ($(NV_TEST_KEY),1)
DEFS += -DRPI_NV_TEST_KEY
endif
endif

CFLAGS  = $(ARCHFLAGS) $(OPT) -g3 -MMD -MP -ffunction-sections -fdata-sections \
          -ffreestanding -DWOLFSSL_USER_SETTINGS -DWOLFTPM_USER_SETTINGS \
          $(LAYOUT) -I. -I$(COMMON_DIR) -I$(SOC_DIR) -I$(WOLFSSL_DIR) -I$(WOLFTPM_DIR) \
          $(DEFS) $(EXTRA_CFLAGS)
APP_WARN = -Wall -Wextra
ASFLAGS  = $(ARCHFLAGS) $(EL2FLAGS) $(LAYOUT) -I$(COMMON_DIR) -I$(SOC_DIR) \
           -MMD -MP
LDSCRIPT = $(COMMON_DIR)/el2.ld
LDFLAGS  = $(ARCHFLAGS) -T $(LDSCRIPT) -nostartfiles -static \
           -Wl,--defsym=MONITOR_SIZE=$(MONITOR_SIZE) -Wl,--build-id=none \
           -Wl,--no-warn-rwx-segments \
           -Wl,-z,max-page-size=4096 -Wl,--gc-sections -Wl,-Map=$(TARGET).map

# The files wolfSSL includes from others (and warns about when built alone)
# are left out.
WOLF_SRCS = $(filter-out %/asn_orig.c %/asn_tsp.c %/evp.c %/evp_pk.c \
              %/misc.c, $(wildcard $(WOLFSSL_DIR)/wolfcrypt/src/*.c))
TPM_SRCS  = $(WOLFTPM_DIR)/src/fwtpm/fwtpm.c \
            $(WOLFTPM_DIR)/src/fwtpm/fwtpm_command.c \
            $(WOLFTPM_DIR)/src/fwtpm/fwtpm_nv.c \
            $(WOLFTPM_DIR)/src/fwtpm/fwtpm_crypto.c \
            $(WOLFTPM_DIR)/src/tpm2_util.c \
            $(WOLFTPM_DIR)/src/tpm2_packet.c \
            $(WOLFTPM_DIR)/src/tpm2_param_enc.c \
            $(WOLFTPM_DIR)/src/tpm2_crypto.c
CLIENT_SRCS = fwtpm_selftest.c \
            $(WOLFTPM_DIR)/src/tpm2.c \
            $(WOLFTPM_DIR)/src/tpm2_wrap.c \
            $(WOLFTPM_DIR)/src/tpm2_util.c \
            $(WOLFTPM_DIR)/src/tpm2_packet.c \
            $(WOLFTPM_DIR)/src/tpm2_param_enc.c \
            $(WOLFTPM_DIR)/src/tpm2_crypto.c
EL2_SRCS  = hvc.c $(COMMON_DIR)/el2.c $(COMMON_DIR)/fdt.c $(COMMON_DIR)/uart.c \
            $(COMMON_DIR)/ramrange.c $(COMMON_DIR)/dev_guard.c \
            $(COMMON_DIR)/mmio.c \
            $(COMMON_DIR)/mbox_guard.c $(SOC_DIR)/smp.c $(SOC_DIR)/dev_table.c
ifeq ($(PCIE_GUARD),1)
EL2_SRCS += $(SOC_DIR)/pcie_guard.c
endif
APP_SRCS  = main.c $(COMMON_DIR)/timer.c \
            $(COMMON_DIR)/rng200.c $(COMMON_DIR)/retarget.c
ifeq ($(NV),1)
APP_SRCS += nv.c nv_start.c fwcrypto.c $(COMMON_DIR)/mbox.c
TPM_SRCS += $(WOLFTPM_DIR)/src/fwtpm/ports/hvc/fwtpm_hvc_nv.c
endif
ASM_SRCS  = $(COMMON_DIR)/startup.S

BUILD = build/$(PLATFORM)
WOLF_OBJS = $(patsubst %.c,$(BUILD)/wolf/%.o,$(notdir $(WOLF_SRCS)))
TPM_OBJS  = $(patsubst %.c,$(BUILD)/tpm/%.o,$(notdir $(TPM_SRCS)))
EL2_OBJS  = $(patsubst %.c,$(BUILD)/el2/%.o,$(notdir $(EL2_SRCS)))
APP_OBJS  = $(patsubst %.c,$(BUILD)/%.o,$(notdir $(APP_SRCS))) \
            $(patsubst %.S,$(BUILD)/%.o,$(notdir $(ASM_SRCS)))
CLIENT_OBJS = $(patsubst %.c,$(BUILD)/client/%.o,$(notdir $(CLIENT_SRCS)))
OBJS      = $(APP_OBJS) $(EL2_OBJS) $(TPM_OBJS) $(WOLF_OBJS)
ifeq ($(SELFTEST),1)
OBJS     += $(BUILD)/client.o
endif

VPATH = $(COMMON_DIR):$(SOC_DIR):$(WOLFSSL_DIR)/wolfcrypt/src:$(WOLFTPM_DIR)/src:$(WOLFTPM_DIR)/src/fwtpm:$(WOLFTPM_DIR)/src/fwtpm/ports/hvc

all: $(TARGET).elf $(TARGET).bin $(OVERLAY)
	$(SIZE) $(TARGET).elf

$(BUILD)/wolf/%.o: %.c | $(BUILD)/wolf
	$(CC) $(CFLAGS) -c $< -o $@
$(BUILD)/tpm/%.o: %.c | $(BUILD)/tpm
	$(CC) $(CFLAGS) -c $< -o $@
$(BUILD)/client/%.o: %.c | $(BUILD)/client
	$(CC) $(CFLAGS) -DFWTPM_SELFTEST_CLIENT -c $< -o $@
$(BUILD)/client.o: $(CLIENT_OBJS)
	$(LD) -r -o $(BUILD)/client-all.o $(CLIENT_OBJS)
	$(OBJCOPY) -G fwtpm_selftest $(BUILD)/client-all.o $@
$(BUILD)/el2/%.o: %.c | $(BUILD)/el2
	$(CC) $(CFLAGS) $(EL2FLAGS) $(APP_WARN) -c $< -o $@
$(BUILD)/%.o: %.c | $(BUILD)
	$(CC) $(CFLAGS) $(APP_WARN) -c $< -o $@
$(BUILD)/%.o: %.S | $(BUILD)
	$(CC) $(ASFLAGS) -c $< -o $@

$(BUILD) $(BUILD)/wolf $(BUILD)/tpm $(BUILD)/el2 $(BUILD)/client:
	mkdir -p $@

# Rewritten only when the options change, so changing one rebuilds
# everything that depends on it.
CONFIG_STAMP = $(BUILD)/config.stamp
STAMP_TEXT   = $(DEFS) $(LAYOUT) $(OPT) $(EXTRA_CFLAGS) $(CROSS_COMPILE) \
               $(abspath $(WOLFSSL_DIR)) $(abspath $(WOLFTPM_DIR))
$(CONFIG_STAMP): FORCE | $(BUILD)
	@echo '$(STAMP_TEXT)' | cmp -s - $@ || echo '$(STAMP_TEXT)' > $@
$(OBJS) $(CLIENT_OBJS) $(OVERLAY): $(CONFIG_STAMP)

$(TARGET).elf: $(OBJS) $(LDSCRIPT)
	$(CC) $(LDFLAGS) $(OBJS) -lc -lgcc -o $@

$(TARGET).bin: $(TARGET).elf
	$(OBJCOPY) -O binary $< $@

# Two steps: in a pipe, make sees only dtc's status and misses an #error.
$(OVERLAY): $(LINUX_DIR)/fwtpm-$(PLATFORM)-overlay.dts | $(BUILD)
	$(CC) -E -P -x assembler-with-cpp -DMONITOR_SIZE=$(MONITOR_SIZE) \
	    $(DEFS) $< -o $(BUILD)/overlay.dts
	$(DTC) -q -@ -I dts -O dtb -o $@ $(BUILD)/overlay.dts

image: $(TARGET).img $(OVERLAY)

# The kernel's path and digest, so another kernel always rebuilds the image.
KERNEL_STAMP = $(BUILD)/kernel.stamp
$(KERNEL_STAMP): FORCE | $(BUILD)
	@test -n "$(KERNEL)" || { echo "set KERNEL=<Linux Image or Image.gz>"; exit 1; }
	@{ echo '$(abspath $(KERNEL))'; sha256sum < '$(KERNEL)'; } > $@.tmp && \
	    { cmp -s $@.tmp $@ && rm $@.tmp || mv $@.tmp $@; }

$(TARGET).img: $(TARGET).bin $(KERNEL_STAMP) $(HOST_DIR)/mkimage.py
	python3 $(HOST_DIR)/mkimage.py --monitor-size $(MONITOR_SIZE) \
	    $(TARGET).bin $(KERNEL) $@

clean:
	rm -rf build $(TARGET).elf $(TARGET).bin $(TARGET).map $(TARGET).img \
	    $(OVERLAY)

-include $(OBJS:.o=.d) $(CLIENT_OBJS:.o=.d)

.PHONY: all image clean FORCE
