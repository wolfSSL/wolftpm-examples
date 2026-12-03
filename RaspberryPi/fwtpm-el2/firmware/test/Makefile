# Makefile - host tests of the monitor's code
#
#   make check      build with AddressSanitizer and UBSan and run (needs dtc)
#
# test_nv and test_fwcrypto build the wolfCrypt sources they need from
# WOLFSSL_DIR and the wolfTPM headers from WOLFTPM_DIR (defaults as in
# firmware/monitor).
#
# Copyright (C) 2006-2026 wolfSSL Inc. GPLv3+ (see source headers).

CC          ?= cc
COMMON       = ../common
SOC          = ../soc/bcm2712
MONITOR      = ../monitor
WOLFSSL_DIR ?= ../../../../../wolfssl
WOLFTPM_DIR ?= ../../../../../wolftpm
CFLAGS       = -O1 -g -Wall -Wextra -fsanitize=address,undefined \
               -fno-sanitize-recover=all -I$(COMMON) -I$(SOC)

WOLF_SRC     = $(addprefix $(WOLFSSL_DIR)/wolfcrypt/src/, aes.c hmac.c \
               sha256.c random.c memory.c wc_port.c logging.c error.c hash.c)
NV_CFLAGS    = -DWOLFSSL_USER_SETTINGS -DWOLFTPM_USER_SETTINGS -Inv \
               -I$(MONITOR) -I$(WOLFSSL_DIR) -I$(WOLFTPM_DIR)

TESTS = test_fdt test_pcie_guard test_mbox_guard test_psci test_smc test_hvc \
        test_fwcrypto test_nv test_nv_start test_nv_start_tk

all: $(TESTS)

test_fdt: test_fdt.c $(COMMON)/fdt.c $(COMMON)/fdt.h $(COMMON)/ramrange.c
	$(CC) $(CFLAGS) -o $@ test_fdt.c $(COMMON)/fdt.c $(COMMON)/ramrange.c

test_pcie_guard: test_pcie_guard.c $(SOC)/pcie_guard.c $(COMMON)/mmio.c
	$(CC) $(CFLAGS) -o $@ test_pcie_guard.c

test_mbox_guard: test_mbox_guard.c $(COMMON)/mbox_guard.c $(COMMON)/mmio.c
	$(CC) $(CFLAGS) -o $@ test_mbox_guard.c

test_psci: test_psci.c ../soc/bcm2711/smp.c ../soc/bcm2711/platform.h
	$(CC) -I../soc/bcm2711 $(CFLAGS) -o $@ test_psci.c

test_smc: test_smc.c $(SOC)/smp.c $(COMMON)/psci.h
	$(CC) $(CFLAGS) -I$(SOC) -o $@ test_smc.c

test_hvc: test_hvc.c $(MONITOR)/hvc.c $(MONITOR)/fwtpm_hvc.h $(MONITOR)/nv.h
	$(CC) $(CFLAGS) -I$(MONITOR) -I$(WOLFTPM_DIR) -o $@ test_hvc.c

test_fwcrypto: test_fwcrypto.c $(MONITOR)/fwcrypto.c $(MONITOR)/fwcrypto.h \
               $(WOLFSSL_DIR)/wolfcrypt/src/memory.c nv/user_settings.h
	@test -d $(WOLFSSL_DIR)/wolfcrypt || { echo "set WOLFSSL_DIR"; exit 1; }
	$(CC) $(CFLAGS) $(NV_CFLAGS) -o $@ test_fwcrypto.c \
	    $(WOLFSSL_DIR)/wolfcrypt/src/memory.c

HVC_NV       = $(WOLFTPM_DIR)/src/fwtpm/ports/hvc/fwtpm_hvc_nv.c

test_nv: test_nv.c $(MONITOR)/nv.c $(MONITOR)/nv.h $(COMMON)/fdt.c \
         nv/user_settings.h $(WOLF_SRC) $(HVC_NV)
	@test -d $(WOLFSSL_DIR)/wolfcrypt || { echo "set WOLFSSL_DIR"; exit 1; }
	@test -d $(WOLFTPM_DIR)/wolftpm || { echo "set WOLFTPM_DIR"; exit 1; }
	$(CC) $(CFLAGS) $(NV_CFLAGS) -DWOLFTPM_FWTPM_HVC -o $@ test_nv.c \
	    $(MONITOR)/nv.c $(COMMON)/fdt.c $(HVC_NV) $(WOLF_SRC)

NV_START_DEPS = test_nv_start.c $(MONITOR)/nv_start.c $(MONITOR)/nv.h \
                $(MONITOR)/fwcrypto.h $(WOLFSSL_DIR)/wolfcrypt/src/memory.c \
                nv/user_settings.h

test_nv_start: $(NV_START_DEPS)
	$(CC) $(CFLAGS) $(NV_CFLAGS) -DWOLFTPM_FWTPM_HVC -o $@ test_nv_start.c \
	    $(WOLFSSL_DIR)/wolfcrypt/src/memory.c

test_nv_start_tk: $(NV_START_DEPS)
	$(CC) $(CFLAGS) $(NV_CFLAGS) -DWOLFTPM_FWTPM_HVC -DRPI_NV_TEST_KEY -o $@ \
	    test_nv_start.c $(WOLFSSL_DIR)/wolfcrypt/src/memory.c

check: $(TESTS)
	./test_fdt
	./test_pcie_guard
	./test_mbox_guard
	./test_psci
	./test_smc
	./test_hvc
	./test_fwcrypto
	./test_nv
	./test_nv_start
	./test_nv_start_tk

clean:
	rm -f $(TESTS)

.PHONY: all check clean
