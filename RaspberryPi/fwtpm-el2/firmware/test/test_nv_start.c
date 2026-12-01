/* test_nv_start.c
 *
 * Host test of the NV start-up policy in the Raspberry Pi EL2 monitor
 * (firmware/monitor/nv_start.c): which key the NV root comes from, when the
 * monitor halts because the firmware keys could not be locked, whether the
 * image still comes off the initramfs, and the flags Linux is told. The
 * firmware, the sealed NV and the halt are stubs. Built once without and once
 * with RPI_NV_TEST_KEY.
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

#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "nv_start.c"

static int failures;

/* how the stubs behave */
static int hmacRc;
static uint32_t lastErr;
static int lockRc;
static int setRootRc;
static int loadRc;
static int bindRc;

/* what the code under test did */
static int setRootCalls, loadCalls, haltCalls, shaCalls;
static uint32_t setRootSource;
static byte setRootKey[FWCRYPTO_HMAC_SIZE];
static char setRootDomain[64];
static jmp_buf haltJmp;

unsigned int fwtpmNvFlags;

int rpi_fwcrypto_hmac(uint32_t keyId, const uint8_t *msg, uint32_t len,
    uint8_t out[FWCRYPTO_HMAC_SIZE])
{
    (void)keyId;
    (void)msg;
    (void)len;
    memset(out, hmacRc == 0 ? 0xD5 : 0, FWCRYPTO_HMAC_SIZE);
    return hmacRc;
}

uint32_t rpi_fwcrypto_last_error(void)
{
    return lastErr;
}

int rpi_fwcrypto_lock_all(uint32_t locks, uint32_t *keysLocked)
{
    (void)locks;
    *keysLocked = lockRc == 0 ? 1 : 0;
    return lockRc;
}

int wc_Sha256Hash(const byte *data, word32 len, byte *hash)
{
    (void)data;
    (void)len;
    shaCalls++;
    memset(hash, 0x7E, FWCRYPTO_HMAC_SIZE);
    return 0;
}

int FWTPM_HVC_NvSetRoot(const byte *root, word32 source, const char *domain)
{
    setRootCalls++;
    memcpy(setRootKey, root, sizeof(setRootKey));
    setRootSource = source;
    snprintf(setRootDomain, sizeof(setRootDomain), "%s", domain);
    return setRootRc;
}

int rpi_nv_load(void *fdt, uint32_t *imageLen)
{
    (void)fdt;
    loadCalls++;
    *imageLen = loadRc == 0 ? 4096 : 0;
    return loadRc;
}

int FWTPM_HVC_NvBindSeeds(const FWTPM_CTX *ctx)
{
    (void)ctx;
    return bindRc;
}

void rpi_halt(void)
{
    haltCalls++;
    longjmp(haltJmp, 1);
}

static void expect(const char *name, int ok)
{
    if (!ok) {
        printf("FAIL %s\n", name);
        failures++;
    }
}

/* Reset the stubs: a programmed device key whose HMAC works, keys that lock,
 * and an image that loads. */
static void reset(void)
{
    hmacRc = 0;
    lastErr = 0;
    lockRc = 0;
    setRootRc = 0;
    loadRc = 0;
    bindRc = 0;
    setRootCalls = loadCalls = haltCalls = shaCalls = 0;
    setRootSource = 0;
    memset(setRootKey, 0, sizeof(setRootKey));
    setRootDomain[0] = '\0';
    fwtpmNvFlags = 0;
}

/* rpi_nv_start, or -1000 when it halted */
static int start(void)
{
    if (setjmp(haltJmp) != 0)
        return -1000;
    return rpi_nv_start(NULL);
}

static int all(const byte *b, int v)
{
    int i;

    for (i = 0; i < FWCRYPTO_HMAC_SIZE; i++) {
        if (b[i] != v)
            return 0;
    }
    return 1;
}

int main(void)
{
    const unsigned int device = FWTPM_HVC_NV_PERSISTENT |
        FWTPM_HVC_NV_DEVICE_KEY;
    int rc;

    reset();
    rc = start();
    expect("device key: starts", rc == 0 && haltCalls == 0);
    expect("device key: root from the HMAC", setRootCalls == 1 &&
        setRootSource == NV_KEY_DEVICE && all(setRootKey, 0xD5));
    expect("device key: domain", strcmp(setRootDomain, RPI_NV_DOMAIN) == 0);
    expect("device key: image loaded once", loadCalls == 1);
    expect("device key: flags", fwtpmNvFlags == device);

    reset();
    loadRc = FWTPM_HVC_NV_FRESH;
    expect("no image: new TPM starts", start() == 0 &&
        fwtpmNvFlags == device);

    reset();
    loadRc = FWTPM_HVC_NV_E_AUTH;
    expect("image rejected: not started", start() == FWTPM_HVC_NV_E_AUTH &&
        fwtpmNvFlags == 0);

    reset();
    loadRc = FWTPM_HVC_NV_E_RNG;
    expect("no RNG: not started", start() == FWTPM_HVC_NV_E_RNG &&
        fwtpmNvFlags == 0);

    reset();
    lockRc = FWCRYPTO_E_NOT_LOCKED;
    expect("device key not locked: halts", start() == -1000 &&
        haltCalls == 1 && setRootCalls == 0 && loadCalls == 0);

    reset();
    hmacRc = -3;
    lastErr = FWCRYPTO_ERR_UNKNOWN;
    lockRc = FWCRYPTO_E_NOT_LOCKED;
    expect("HMAC failed, keys not locked: halts", start() == -1000 &&
        setRootCalls == 0);

    reset();
    hmacRc = -3;
    lastErr = FWCRYPTO_ERR_UNKNOWN;
    rc = start();
    expect("HMAC failed: not started, no root", rc != 0 &&
        setRootCalls == 0 && haltCalls == 0 && fwtpmNvFlags == 0);
    expect("HMAC failed: image still taken off the initramfs",
        loadCalls == 1);

    reset();
    setRootRc = BAD_FUNC_ARG;
    expect("root refused: not started, image taken off", start() != 0 &&
        loadCalls == 1 && fwtpmNvFlags == 0);

    reset();
    hmacRc = -3;
    lastErr = FWCRYPTO_ERR_KEY_NOT_SET;
    lockRc = FWCRYPTO_E_NOT_LOCKED;
    rc = start();
    expect("key not programmed: an unlocked key does not halt",
        rc != -1000 && haltCalls == 0);
    expect("key not programmed: image taken off", loadCalls == 1);
#ifdef RPI_NV_TEST_KEY
    expect("key not programmed: test key", rc == 0 && shaCalls == 1 &&
        setRootSource == NV_KEY_TEST && all(setRootKey, 0x7E));
    expect("key not programmed: flags", fwtpmNvFlags ==
        FWTPM_HVC_NV_PERSISTENT);
#else
    expect("key not programmed: not started", rc != 0 && shaCalls == 0 &&
        setRootCalls == 0 && fwtpmNvFlags == 0);
#endif

    reset();
    fwtpmNvFlags = device;
    rpi_nv_bind(NULL);
    expect("seeds kept: flags kept", fwtpmNvFlags == device);
    bindRc = 1;
    rpi_nv_bind(NULL);
    expect("new lineage: flags kept", fwtpmNvFlags == device);
    bindRc = -1;
    rpi_nv_bind(NULL);
    expect("seed check failed: NV not exported", fwtpmNvFlags == 0);

    printf("%s: %d failure%s\n", failures ? "FAIL" : "PASS", failures,
        failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
