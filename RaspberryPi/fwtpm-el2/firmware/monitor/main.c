/* main.c
 *
 * Raspberry Pi EL2 monitor with the wolfTPM fwTPM. Brings up stage-2, starts
 * the fwTPM in the monitor's own memory (seeded from the RNG200, with its NV
 * loaded from the sealed image the firmware placed after the initramfs, or
 * volatile with NV=0), optionally runs the boot self-test, then boots the
 * Linux Image that follows the monitor at EL1.
 *
 * Copyright (C) 2006-2026 wolfSSL Inc.
 *
 * This file is part of wolfTPM.
 *
 * wolfTPM is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 *
 * wolfTPM is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <wolftpm/tpm2_types.h>
#include <wolftpm/fwtpm/fwtpm.h>
#include <wolftpm/fwtpm/fwtpm_command.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "platform.h"
#include "el2.h"
#include "fwtpm_hvc.h"
#ifdef RPI_NV
#include <wolfssl/wolfcrypt/memory.h>
#include <wolfssl/wolfcrypt/sha256.h>
#include <wolftpm/fwtpm/fwtpm_nv.h>
#include "fwcrypto.h"
#include "nv.h"
#endif
#include "fwtpm_selftest.h"
#include "dev_guard.h"
#include "mbox_guard.h"
#ifdef RPI_PCIE_GUARD
#include "pcie_guard.h"
#endif
#include "retarget.h"
#include "timer.h"
#include "uart.h"

#define ARM64_IMAGE_MAGIC   0x644d5241U /* "ARM\x64" at offset 56 */

extern char __monitor_start[];
extern char _end[];
extern char el2_stacks[];

static FWTPM_CTX fwtpmCtx;
static byte fwtpmCmd[FWTPM_MAX_COMMAND_SIZE];
static byte fwtpmRsp[FWTPM_MAX_COMMAND_SIZE];
static int fwtpmReady;
unsigned int fwtpmNvFlags;

void main(void *fdt);

/* The fwTPM needs a response buffer of FWTPM_MAX_COMMAND_SIZE whatever the
 * caller has, so the response is staged. */
int fwtpm_command(const unsigned char* cmd, unsigned int cmdSz,
    unsigned char* rsp, unsigned int rspMax, unsigned int* rspSz)
{
    int rc;
    int sz = (int)sizeof(fwtpmRsp);

    if (!fwtpmReady || cmd == NULL || rsp == NULL || rspSz == NULL ||
            cmdSz > FWTPM_MAX_COMMAND_SIZE)
        return -1;
    rc = FWTPM_ProcessCommand(&fwtpmCtx, cmd, (int)cmdSz, fwtpmRsp, &sz, 0);
    if (rc != TPM_RC_SUCCESS || sz < 0 || (unsigned int)sz > rspMax)
        return -1;
    memcpy(rsp, fwtpmRsp, (size_t)sz);
    *rspSz = (unsigned int)sz;
    return 0;
}

/* The command is copied out of payload memory before it is parsed, so the
 * payload cannot change it under the fwTPM. */
int fwtpm_hvc_command(void* guestBuf, unsigned int cmdSz, unsigned int* rspSz)
{
    if (cmdSz > sizeof(fwtpmCmd))
        return -1;
    memcpy(fwtpmCmd, guestBuf, cmdSz);
    return fwtpm_command(fwtpmCmd, cmdSz, (unsigned char*)guestBuf,
        FWTPM_HVC_BUF_SIZE, rspSz);
}

#ifdef RPI_NV
int fwtpm_hvc_nv_export(void* guestBuf, unsigned int bufSz,
    unsigned int* imageSz, unsigned long long* generation)
{
    uint32_t sz = 0;
    uint64_t gen = 0;
    int rc;

    rc = rpi_nv_export((uint8_t*)guestBuf, bufSz, &sz, &gen);
    *imageSz = sz;
    *generation = gen;
    return rc;
}

/* Root secret for the NV keys: an HMAC with the OTP device private key over a
 * fixed label, which the firmware computes without revealing the key. Then
 * every firmware key is locked until the next reset, so the payload can
 * neither read the key nor ask for the same HMAC. */
static int fwtpm_nv_root(uint32_t* source)
{
    static const char label[] = "wolfTPM fwTPM RPi NV root v1";
    uint8_t root[FWCRYPTO_HMAC_SIZE];
    uint32_t err = 0, keys = 0;
    int rc, lockRc;

    rc = rpi_fwcrypto_hmac(FWCRYPTO_KEY_DEVICE, (const uint8_t*)label,
        (uint32_t)sizeof(label) - 1, root);
    *source = NV_KEY_DEVICE;
    if (rc != 0) {
        err = rpi_fwcrypto_last_error();
        printf("nv: device key HMAC failed (%d, firmware error %u%s)\n", rc,
            (unsigned int)err,
            err == FWCRYPTO_ERR_KEY_NOT_SET ? ": OTP key not programmed" : "");
#ifdef RPI_NV_TEST_KEY
        if (err == FWCRYPTO_ERR_KEY_NOT_SET) {
            static const char testLabel[] =
                "wolfTPM fwTPM RPi NV TEST KEY - NOT SECRET";
            rc = wc_Sha256Hash((const byte*)testLabel,
                (word32)sizeof(testLabel) - 1, root);
            *source = NV_KEY_TEST;
            printf("nv: using the public test key: NV is not secret\n");
        }
#endif
    }

    lockRc = rpi_fwcrypto_lock_all(FWCRYPTO_LOCK_ALL, &keys);
    printf("nv: firmware keys locked until reset: %s (%u key%s)\n",
        lockRc == 0 ? "yes" : "NO", (unsigned int)keys,
        keys == 1 ? "" : "s");
    /* Only a key the firmware reports as not programmed has no secret to
     * protect; any other failure to lock could leave it to the payload. */
    if (lockRc != 0 && err != FWCRYPTO_ERR_KEY_NOT_SET) {
        wc_ForceZero(root, sizeof(root));
        printf("nv: the payload could use the device key; not starting it\n");
        for (;;)
            __asm__ volatile("wfi");
    }
    if (rc == 0)
        rc = rpi_nv_set_root(root, *source);
    wc_ForceZero(root, sizeof(root));
    return rc;
}

static int fwtpm_nv_start(void* fdt)
{
    uint32_t source = 0, imageLen = 0;
    int rc;

    rc = fwtpm_nv_root(&source);
    if (rc == 0) {
        rc = rpi_nv_load(fdt, &imageLen);
        printf("nv: %s (%u-byte image, %s key)\n",
            rc == NV_FRESH ? "no image, new TPM seeds" :
            rc == 0 ? "image loaded" :
            rc == NV_E_RNG ? "no image and no RNG, fwTPM not started" :
            "image REJECTED, fwTPM not started",
            (unsigned int)imageLen,
            source == NV_KEY_DEVICE ? "device" : "test");
        if (rc == NV_FRESH)
            rc = 0;
    }
    else {
        /* The image must still come off the initramfs. */
        (void)rpi_nv_load(fdt, &imageLen);
        printf("nv: no NV key, fwTPM not started\n");
    }
    if (rc == 0)
        fwtpmNvFlags = FWTPM_HVC_NV_PERSISTENT |
            (source == NV_KEY_DEVICE ? FWTPM_HVC_NV_DEVICE_KEY : 0);
    return rc;
}
#endif

static UINT64 fwtpm_clock_ms(void* halCtx)
{
    (void)halCtx;
    return (UINT64)rpi_millis();
}

/* The stacks start zeroed, so the deepest non-zero byte marks the use. */
static unsigned long stack_used(int cpu)
{
    const char* base = el2_stacks + (unsigned long)cpu * EL2_STACK_SIZE;
    unsigned long i = 0;

    while (i < EL2_STACK_SIZE && base[i] == 0)
        i++;
    return EL2_STACK_SIZE - i;
}

/* Register the HALs and initialise the fwTPM; FWTPM_Cleanup clears both. */
static int fwtpm_init_ctx(void)
{
    int rc = 0;
#ifdef RPI_NV
    FWTPM_NV_HAL hal;

    rpi_nv_hal(&hal);
    rc = FWTPM_NV_SetHAL(&fwtpmCtx, &hal);
#endif
    if (rc == 0)
        rc = FWTPM_Clock_SetHAL(&fwtpmCtx, fwtpm_clock_ms, NULL);
    if (rc == 0)
        rc = FWTPM_Init(&fwtpmCtx);
    return rc;
}

static int fwtpm_start(void* fdt, int rngHidden)
{
    int rc = 0;
    uint64_t t0;

#ifdef RPI_NV
    rc = fwtpm_nv_start(fdt);
#else
    (void)fdt;
#endif
    /* Linux driving the RNG200 too would starve or reset the fwTPM's seed */
    if (rc == 0 && !rngHidden) {
        printf("fwtpm: the device tree leaves the RNG200 to Linux (overlay "
            "missing?), fwTPM not started\n");
        rc = -1;
    }
    if (rc == 0) {
        t0 = rpi_micros();
        rc = fwtpm_init_ctx();
        printf("fwtpm: %s, FWTPM_Init rc %d in %lu us, FWTPM_CTX %lu bytes\n",
            FWTPM_GetVersionString(), rc, (unsigned long)(rpi_micros() - t0),
            (unsigned long)sizeof(fwtpmCtx));
    }
#ifdef RPI_NV
    /* FWTPM_Init makes new seeds when it cannot use the journal it was
     * given; the image then belongs to a new TPM. */
    if (rc == 0) {
        int bound = rpi_nv_bind_seeds(&fwtpmCtx);

        if (bound > 0) {
            printf("nv: the journal did not give the TPM its seeds; "
                "new lineage\n");
        }
        else if (bound < 0) {
            printf("nv: seed check failed (%d), NV not exported\n", bound);
            fwtpmNvFlags = 0;
        }
    }
#endif
    fwtpmReady = (rc == 0);
    if (!fwtpmReady)
        fwtpmNvFlags = 0;
    return rc;
}

#ifdef FWTPM_SELFTEST
/* The self-test ends with TPM2_Shutdown; starting the fwTPM again from its
 * journal gives Linux a TPM that has not been started, as after a reset,
 * whose Startup(CLEAR) then drops what the self-test left behind. */
static void fwtpm_selftest_run(void)
{
    int rc;

    (void)fwtpm_selftest();
    rc = FWTPM_Cleanup(&fwtpmCtx);
    if (rc == 0)
        rc = fwtpm_init_ctx();
    if (rc != 0) {
        printf("fwtpm: restart after the self-test failed (%d)\n", rc);
        fwtpmReady = 0;
        fwtpmNvFlags = 0;
    }
}
#endif

void main(void *fdt)
{
    const uint32_t *image = (const uint32_t *)(uintptr_t)PAYLOAD_BASE;
    int rngHidden = 0;

    uart_init();
    uart_puts("\nwolfTPM EL2 monitor, " PLAT_NAME "\n");
    el2_tables_init();
    el2_cpu_init(1);
    el2_require_reserved(fdt);
    el2_ram_init(fdt);
    printf("el2: stage-2 on, hidden 0x0-0x%x 0x%x-0x%x\n", PLAT_FW_SIZE - 1,
        MONITOR_BASE, PAYLOAD_BASE - 1);
    if (rpi_dev_guard_init(fdt, &rngHidden) < 0) {
        printf("el2: could not hide disabled devices, payload not started\n");
        for (;;)
            __asm__ volatile("wfi");
    }
#ifdef RPI_PCIE_GUARD
    {
        int disabled = rpi_pcie_guard_init(fdt);

        if (disabled < 0) {
            printf("el2: could not guard the PCIe windows, payload not "
                "started\n");
            for (;;)
                __asm__ volatile("wfi");
        }
        printf("el2: PCIe inbound windows guarded, %d left by the boot "
            "firmware disabled\n", disabled);
    }
#endif

    if (fwtpm_start(fdt, rngHidden) == 0) {
#ifdef FWTPM_SELFTEST
        fwtpm_selftest_run();
#endif
    }
    printf("el2: image %lu bytes, heap peak %lu of %lu, stack %lu of %lu\n",
        (unsigned long)(_end - __monitor_start),
        (unsigned long)rpi_heap_high_water(), (unsigned long)rpi_heap_size(),
        stack_used(0), (unsigned long)EL2_STACK_SIZE);

    if (image[14] != ARM64_IMAGE_MAGIC) {
        printf("el2: no arm64 Image at 0x%x\n", PAYLOAD_BASE);
        return;
    }
    /* last: the monitor's own firmware calls are done */
    if (rpi_mbox_guard_init() != 0) {
        printf("el2: could not trap the mailbox, payload not started\n");
        for (;;)
            __asm__ volatile("wfi");
    }
    if (soc_smp_init(fdt) != 0) {
        printf("el2: payload not started\n");
        for (;;)
            __asm__ volatile("wfi");
    }
    printf("el2: cpu0 entering EL1 at 0x%x\n", PAYLOAD_BASE);
    el2_enter_el1(PAYLOAD_BASE, (uint64_t)(uintptr_t)fdt);
}
