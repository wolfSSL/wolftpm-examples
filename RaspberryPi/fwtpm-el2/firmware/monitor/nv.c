/* nv.c
 *
 * Persistent NV for the fwTPM in the Raspberry Pi EL2 monitor. The fwTPM
 * journal lives in monitor RAM, which the payload cannot map. It leaves the
 * monitor only as a sealed image (AES-256-GCM): the payload stores the image
 * on the boot partition and the Pi firmware loads it back, appended to the
 * initramfs, at the next boot. The payload can drop or replay an image but
 * cannot read or forge one.
 *
 * Image layout, little endian:
 *   0   magic "FWTPMNV1"     8
 *   8   version              4
 *   12  key source           4   NV_KEY_*
 *   16  journal bytes        4   the rest of the region reads as erased
 *   20  region size          4
 *   24  sequence             8   NV generation when sealed
 *   32  lineage              8   random, chosen when the TPM got new seeds
 *   40  seed check           8   HMAC of the hierarchy seeds, truncated
 *   48  GCM nonce           12
 *   60  GCM tag             16
 *   76  reserved             4
 *   80  ciphertext
 *   then a 16-byte tail: image length (4), 0 (4), "FWNVTAIL" (8)
 * Bytes 0-47 are the GCM additional data. The lineage lets the payload tell
 * an image of a newly started TPM from one that continues the stored state;
 * the seed check catches a TPM that started new seeds from a journal it could
 * not use, so that it gets a new lineage too.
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

#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/aes.h>
#include <wolfssl/wolfcrypt/hmac.h>
#include <wolfssl/wolfcrypt/memory.h>
#include <wolfssl/wolfcrypt/random.h>
#include <wolftpm/tpm2_types.h>
#include <wolftpm/fwtpm/fwtpm.h>
#include <wolftpm/fwtpm/fwtpm_nv.h>

#include <stdint.h>
#include <string.h>

#include "platform.h"
#include "el2.h"
#include "fdt.h"
#include "nv.h"

#define NV_VERSION      3
#define NV_KEY_SIZE     32
#define NV_REGION_SIZE  FWTPM_NV_MAX_SIZE

static const uint8_t nvMagic[8] = { 'F','W','T','P','M','N','V','1' };
static const uint8_t nvTailMagic[8] = { 'F','W','N','V','T','A','I','L' };

uint64_t rpiNvGeneration;
const uint32_t rpiNvExportMax = NV_HDR_SIZE + NV_REGION_SIZE + NV_TAIL_SIZE;

static uint8_t nvRam[NV_REGION_SIZE];
static uint8_t nvSeal[NV_HDR_SIZE + NV_REGION_SIZE + NV_TAIL_SIZE]
    __attribute__((aligned(16)));
static uint8_t nvSealKey[NV_KEY_SIZE];
static uint8_t nvJournalKey[NV_KEY_SIZE];
static uint32_t nvKeySource;
static uint8_t nvLineage[NV_LINEAGE_SIZE];
static uint8_t nvSeedCheck[NV_SEEDCHK_SIZE];
/* the TPM whose seeds each export is checked against (seeds change with
 * TPM2_Clear, ChangeEPS and ChangePPS) */
static const FWTPM_CTX *nvCtx;
static WC_RNG nvRng;
static Aes nvAes;

static void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t get_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static int nv_hal_read(void *ctx, word32 off, byte *buf, word32 size)
{
    (void)ctx;
    if (off > NV_REGION_SIZE || size > NV_REGION_SIZE - off)
        return -1;
    memcpy(buf, nvRam + off, size);
    return 0;
}

static int nv_hal_write(void *ctx, word32 off, const byte *buf, word32 size)
{
    (void)ctx;
    if (off > NV_REGION_SIZE || size > NV_REGION_SIZE - off)
        return -1;
    memcpy(nvRam + off, buf, size);
    __atomic_fetch_add(&rpiNvGeneration, 1, __ATOMIC_RELAXED);
    return 0;
}

static int nv_hal_erase(void *ctx, word32 off, word32 size)
{
    (void)ctx;
    if (off > NV_REGION_SIZE || size > NV_REGION_SIZE - off)
        return -1;
    memset(nvRam + off, 0xFF, size);
    __atomic_fetch_add(&rpiNvGeneration, 1, __ATOMIC_RELAXED);
    return 0;
}

static int nv_hal_integrity_key(void *ctx, byte *key, word32 *keySz)
{
    (void)ctx;
    memcpy(key, nvJournalKey, NV_KEY_SIZE);
    *keySz = NV_KEY_SIZE;
    return 0;
}

int rpi_nv_set_root(const uint8_t root[32], uint32_t source)
{
    static const char sealInfo[] = "fwtpm-rpi nv seal v1";
    static const char journalInfo[] = "fwtpm-rpi nv journal v1";
    int rc, rngInit = 0, aesInit = 0;

    if (nvKeySource != 0) {
        wc_FreeRng(&nvRng);
        wc_AesFree(&nvAes);
        nvKeySource = 0;
    }
    rc = wc_HKDF(WC_SHA256, root, NV_KEY_SIZE, NULL, 0,
        (const byte *)sealInfo, (word32)sizeof(sealInfo) - 1,
        nvSealKey, NV_KEY_SIZE);
    if (rc == 0)
        rc = wc_HKDF(WC_SHA256, root, NV_KEY_SIZE, NULL, 0,
            (const byte *)journalInfo, (word32)sizeof(journalInfo) - 1,
            nvJournalKey, NV_KEY_SIZE);
    if (rc == 0) {
        rc = wc_InitRng(&nvRng);
        rngInit = (rc == 0);
    }
    if (rc == 0) {
        rc = wc_AesInit(&nvAes, NULL, INVALID_DEVID);
        aesInit = (rc == 0);
    }
    if (rc == 0)
        rc = wc_AesGcmSetKey(&nvAes, nvSealKey, NV_KEY_SIZE);
    if (rc != 0) {
        if (aesInit)
            wc_AesFree(&nvAes);
        if (rngInit)
            wc_FreeRng(&nvRng);
        wc_ForceZero(nvSealKey, sizeof(nvSealKey));
        wc_ForceZero(nvJournalKey, sizeof(nvJournalKey));
        return rc;
    }
    nvKeySource = source;
    return 0;
}

void rpi_nv_hal(FWTPM_NV_HAL *hal)
{
    memset(hal, 0, sizeof(*hal));
    hal->read = nv_hal_read;
    hal->write = nv_hal_write;
    hal->erase = nv_hal_erase;
    hal->get_integrity_key = nv_hal_integrity_key;
    hal->maxSize = NV_REGION_SIZE;
}

static uint64_t prop_get(const uint8_t *p, uint32_t len)
{
    return (len == 8) ? (((uint64_t)fdt_be32(p) << 32) | fdt_be32(p + 4)) :
        fdt_be32(p);
}

static void prop_set(uint8_t *p, uint32_t len, uint64_t v)
{
    uint32_t i;

    for (i = 0; i < len; i++)
        p[i] = (uint8_t)(v >> (8 * (len - 1 - i)));
    el2_dcache_clean(p, len, 0);
}

static int nv_unseal(const uint8_t *img, uint32_t imgLen)
{
    uint32_t plainLen;
    int rc;

    if (get_le32(img + 8) != NV_VERSION ||
            get_le32(img + 20) != NV_REGION_SIZE)
        return NV_E_FORMAT;
    if (nvKeySource == 0 || get_le32(img + 12) != nvKeySource)
        return NV_E_KEY_SOURCE;
    plainLen = get_le32(img + 16);
    if (plainLen > NV_REGION_SIZE ||
            imgLen != NV_HDR_SIZE + plainLen + NV_TAIL_SIZE)
        return NV_E_FORMAT;
    rc = wc_AesGcmDecrypt(&nvAes, nvRam, img + NV_HDR_SIZE, plainLen,
        img + NV_NONCE, NV_NONCE_SIZE, img + NV_TAG, NV_TAG_SIZE, img,
        NV_AAD_SIZE);
    if (rc != 0) {
        memset(nvRam, 0xFF, sizeof(nvRam));
        return NV_E_AUTH;
    }
    memcpy(nvLineage, img + NV_LINEAGE, NV_LINEAGE_SIZE);
    memcpy(nvSeedCheck, img + NV_SEEDCHK, NV_SEEDCHK_SIZE);
    return 0;
}

static int nv_find(void *fdt, uint32_t *imageLen)
{
    uint8_t *startProp, *endProp;
    uint32_t startLen, endLen, imgLen;
    uint64_t start, end;
    const uint8_t *tail, *img;

    *imageLen = 0;
    memset(nvRam, 0xFF, sizeof(nvRam));
    memset(nvSeedCheck, 0, sizeof(nvSeedCheck));
    startProp = fdt_find_prop(fdt, "chosen", "linux,initrd-start", &startLen);
    endProp = fdt_find_prop(fdt, "chosen", "linux,initrd-end", &endLen);
    if (startProp == NULL || endProp == NULL ||
            (startLen != 4 && startLen != 8) || (endLen != 4 && endLen != 8))
        return NV_FRESH;
    start = prop_get(startProp, startLen);
    end = prop_get(endProp, endLen);
    if (end < start + NV_HDR_SIZE + NV_TAIL_SIZE ||
            !el2_guest_range_ok(start, end - start))
        return NV_FRESH;

    tail = (const uint8_t *)(uintptr_t)(end - NV_TAIL_SIZE);
    if (memcmp(tail + 8, nvTailMagic, sizeof(nvTailMagic)) != 0)
        return NV_FRESH;
    imgLen = get_le32(tail);
    if (imgLen < NV_HDR_SIZE + NV_TAIL_SIZE || imgLen > end - start)
        return NV_E_FORMAT;
    img = (const uint8_t *)(uintptr_t)(end - imgLen);

    /* The kernel rejects an initramfs with anything after it, so the image
     * is cut off whatever its content. */
    prop_set(endProp, endLen, end - imgLen);
    *imageLen = imgLen;
    if (memcmp(img, nvMagic, sizeof(nvMagic)) != 0)
        return NV_E_FORMAT;
    return nv_unseal(img, imgLen);
}

int rpi_nv_load(void *fdt, uint32_t *imageLen)
{
    int rc = nv_find(fdt, imageLen);

    /* new seeds: a new lineage */
    if (rc == NV_FRESH && nvKeySource != 0 &&
            wc_RNG_GenerateBlock(&nvRng, nvLineage, NV_LINEAGE_SIZE) != 0)
        return NV_E_RNG;
    return rc;
}

static int nv_seed_mac(const FWTPM_CTX *ctx, uint8_t mac[NV_SEEDCHK_SIZE])
{
    uint8_t full[WC_SHA256_DIGEST_SIZE];
    Hmac hmac;
    int rc;

    rc = wc_HmacInit(&hmac, NULL, INVALID_DEVID);
    if (rc == 0)
        rc = wc_HmacSetKey(&hmac, WC_SHA256, nvJournalKey, NV_KEY_SIZE);
    if (rc == 0)
        rc = wc_HmacUpdate(&hmac, ctx->endorsementSeed,
            sizeof(ctx->endorsementSeed));
    if (rc == 0)
        rc = wc_HmacUpdate(&hmac, ctx->ownerSeed, sizeof(ctx->ownerSeed));
    if (rc == 0)
        rc = wc_HmacUpdate(&hmac, ctx->platformSeed, sizeof(ctx->platformSeed));
    if (rc == 0)
        rc = wc_HmacFinal(&hmac, full);
    wc_HmacFree(&hmac);
    if (rc == 0)
        memcpy(mac, full, NV_SEEDCHK_SIZE);
    wc_ForceZero(full, sizeof(full));
    return rc;
}

int rpi_nv_bind_seeds(const FWTPM_CTX *ctx)
{
    uint8_t mac[NV_SEEDCHK_SIZE];
    uint8_t zero[NV_SEEDCHK_SIZE];
    int rc, changed = 0;

    nvCtx = ctx;
    rc = nv_seed_mac(ctx, mac);
    memset(zero, 0, sizeof(zero));
    /* A fresh TPM has a new lineage already; an image whose seeds the TPM
     * did not take was not used, so the state is a new TPM as well. */
    if (rc == 0 && memcmp(mac, nvSeedCheck, NV_SEEDCHK_SIZE) != 0 &&
            memcmp(nvSeedCheck, zero, sizeof(zero)) != 0) {
        rc = wc_RNG_GenerateBlock(&nvRng, nvLineage, NV_LINEAGE_SIZE);
        changed = 1;
    }
    if (rc != 0)
        return rc;
    return changed;
}

int rpi_nv_export(uint8_t *out, uint32_t outMax, uint32_t *outSz,
    uint64_t *seq)
{
    uint64_t gen = __atomic_load_n(&rpiNvGeneration, __ATOMIC_RELAXED);
    uint32_t used = NV_REGION_SIZE;
    uint32_t total;
    uint8_t *tail;
    int rc;

    while (used > 0 && nvRam[used - 1] == 0xFF)
        used--;
    total = NV_HDR_SIZE + used + NV_TAIL_SIZE;
    *outSz = total;
    if (outMax < total)
        return NV_E_SIZE;

    memset(nvSeal, 0, NV_HDR_SIZE);
    memcpy(nvSeal, nvMagic, sizeof(nvMagic));
    put_le32(nvSeal + 8, NV_VERSION);
    put_le32(nvSeal + 12, nvKeySource);
    put_le32(nvSeal + 16, used);
    put_le32(nvSeal + 20, NV_REGION_SIZE);
    put_le32(nvSeal + 24, (uint32_t)gen);
    put_le32(nvSeal + 28, (uint32_t)(gen >> 32));
    memcpy(nvSeal + NV_LINEAGE, nvLineage, NV_LINEAGE_SIZE);
    rc = 0;
    if (nvCtx != NULL)
        rc = nv_seed_mac(nvCtx, nvSeal + NV_SEEDCHK);
    if (rc == 0)
        rc = wc_RNG_GenerateBlock(&nvRng, nvSeal + NV_NONCE, NV_NONCE_SIZE);
    /* Sealed in monitor memory: GCM reads back the ciphertext for the tag,
     * which the payload could otherwise change in between. */
    if (rc == 0)
        rc = wc_AesGcmEncrypt(&nvAes, nvSeal + NV_HDR_SIZE, nvRam, used,
            nvSeal + NV_NONCE, NV_NONCE_SIZE, nvSeal + NV_TAG, NV_TAG_SIZE,
            nvSeal, NV_AAD_SIZE);
    if (rc != 0)
        return rc;
    tail = nvSeal + NV_HDR_SIZE + used;
    put_le32(tail, total);
    put_le32(tail + 4, 0);
    memcpy(tail + 8, nvTailMagic, sizeof(nvTailMagic));
    memcpy(out, nvSeal, total);
    *seq = gen;
    return 0;
}
