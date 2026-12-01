/* nv_start.c
 *
 * Start-up of the persistent NV in the Raspberry Pi EL2 monitor: the root
 * secret from the OTP device key (or the public test key), locking the
 * firmware keys, loading the image, and the flags Linux is told.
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
#include <wolfssl/wolfcrypt/memory.h>
#include <wolfssl/wolfcrypt/sha256.h>

#include <stdint.h>
#include <stdio.h>

#include "fwtpm_hvc.h"
#include "fwcrypto.h"
#include "nv.h"

/* Root secret for the NV keys: an HMAC with the OTP device private key over a
 * fixed label, which the firmware computes without revealing the key. Then
 * every firmware key is locked until the next reset, so the payload can
 * neither read the key nor ask for the same HMAC. */
static int nv_root(uint32_t* source)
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
        rpi_halt();
    }
    if (rc == 0)
        rc = FWTPM_HVC_NvSetRoot(root, *source, RPI_NV_DOMAIN);
    wc_ForceZero(root, sizeof(root));
    return rc;
}

int rpi_nv_start(void* fdt)
{
    uint32_t source = 0, imageLen = 0;
    int rc;

    rc = nv_root(&source);
    if (rc == 0) {
        rc = rpi_nv_load(fdt, &imageLen);
        printf("nv: %s (%u-byte image, %s key)\n",
            rc == FWTPM_HVC_NV_FRESH ? "no image, new TPM seeds" :
            rc == 0 ? "image loaded" :
            rc == FWTPM_HVC_NV_E_RNG ?
                "no image and no RNG, fwTPM not started" :
            "image REJECTED, fwTPM not started",
            (unsigned int)imageLen,
            source == NV_KEY_DEVICE ? "device" : "test");
        if (rc == FWTPM_HVC_NV_FRESH)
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

/* FWTPM_Init makes new seeds when it cannot use the journal it was given; the
 * image then belongs to a new TPM. */
void rpi_nv_bind(const FWTPM_CTX* ctx)
{
    int bound = FWTPM_HVC_NvBindSeeds(ctx);

    if (bound > 0) {
        printf("nv: the journal did not give the TPM its seeds; "
            "new lineage\n");
    }
    else if (bound < 0) {
        printf("nv: seed check failed (%d), NV not exported\n", bound);
        fwtpmNvFlags = 0;
    }
}
