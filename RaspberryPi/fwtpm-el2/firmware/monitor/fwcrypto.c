/* fwcrypto.c
 *
 * The VPU firmware's crypto service on the OTP device private key, used
 * before the payload starts: one HMAC with the key, then a lock on every
 * firmware key that lasts until the next reset, so the payload can neither
 * read the key nor ask for the same HMAC.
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

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/memory.h>

#include "fwcrypto.h"
#include "mbox.h"

#define TAG_GET_LAST_ERROR      0x0003008eU
#define TAG_GET_NUM_KEYS        0x0003008fU
#define TAG_GET_KEY_STATUS      0x00030090U
#define TAG_SET_KEY_STATUS      0x00038090U
#define TAG_HMAC_SHA256         0x00030092U
#define FW_STATUS_ERROR         0x80000000U
#define FW_HMAC_MSG_MAX         64
#define FW_MAX_KEYS             16

/* size, code, tag, value buffer size, request/response size */
#define FW_HDR_WORDS            5

struct fw_msg {
    uint32_t hdr[FW_HDR_WORDS];
    uint32_t value[4];
    uint32_t end;
} __attribute__((aligned(16)));

struct fw_hmac_msg {
    uint32_t hdr[FW_HDR_WORDS];
    uint32_t flags;     /* response: status */
    uint32_t keyId;     /* response: length */
    uint32_t length;    /* response: first word of the HMAC */
    uint8_t message[FW_HMAC_MSG_MAX];
    uint32_t end;
} __attribute__((aligned(16)));

/* the response HMAC overlays length and message */
_Static_assert(offsetof(struct fw_hmac_msg, length) + FWCRYPTO_HMAC_SIZE <=
    offsetof(struct fw_hmac_msg, end), "HMAC response does not fit");

static struct fw_msg fwMsg;
static struct fw_hmac_msg fwHmac;

static int fw_simple(uint32_t tag, uint32_t valueSize, uint32_t v0,
    uint32_t v1, uint32_t *out)
{
    int rc;

    memset(&fwMsg, 0, sizeof(fwMsg));
    fwMsg.hdr[0] = sizeof(fwMsg);
    fwMsg.hdr[2] = tag;
    fwMsg.hdr[3] = valueSize;
    fwMsg.value[0] = v0;
    fwMsg.value[1] = v1;
    rc = rpi_mbox_property(&fwMsg, sizeof(fwMsg));
    if (rc != 0)
        return rc;
    if ((fwMsg.hdr[4] & MBOX_TAG_RESPONSE) == 0)
        return MBOX_E_FIRMWARE;
    if (out != NULL)
        *out = fwMsg.value[0];
    return 0;
}

uint32_t rpi_fwcrypto_last_error(void)
{
    uint32_t err = 0;

    if (fw_simple(TAG_GET_LAST_ERROR, 4, 0, 0, &err) != 0)
        return FWCRYPTO_ERR_UNKNOWN;
    return err;
}

int rpi_fwcrypto_hmac(uint32_t keyId, const uint8_t *msg, uint32_t len,
    uint8_t out[FWCRYPTO_HMAC_SIZE])
{
    int rc;

    if (len > FW_HMAC_MSG_MAX)
        return MBOX_E_ARG;
    memset(&fwHmac, 0, sizeof(fwHmac));
    fwHmac.hdr[0] = sizeof(fwHmac);
    fwHmac.hdr[2] = TAG_HMAC_SHA256;
    /* large enough for the request and for the status, length and HMAC */
    fwHmac.hdr[3] = 3 * sizeof(uint32_t) + FW_HMAC_MSG_MAX;
    fwHmac.keyId = keyId;
    fwHmac.length = len;
    memcpy(fwHmac.message, msg, len);
    rc = rpi_mbox_property(&fwHmac, sizeof(fwHmac));
    /* the HMAC overlays the request, so a short reply would leave the
     * request in its place */
    if (rc == 0 && ((fwHmac.hdr[4] & MBOX_TAG_RESPONSE) == 0 ||
            (fwHmac.hdr[4] & ~MBOX_TAG_RESPONSE) <
                2 * sizeof(uint32_t) + FWCRYPTO_HMAC_SIZE ||
            (fwHmac.flags & FW_STATUS_ERROR) != 0 ||
            fwHmac.keyId != FWCRYPTO_HMAC_SIZE))
        rc = MBOX_E_FIRMWARE;
    if (rc == 0)
        memcpy(out, (const uint8_t *)&fwHmac +
            offsetof(struct fw_hmac_msg, length), FWCRYPTO_HMAC_SIZE);
    wc_ForceZero(&fwHmac, sizeof(fwHmac));
    return rc;
}

int rpi_fwcrypto_lock_all(uint32_t locks, uint32_t *keysLocked)
{
    uint32_t n = 0, id, status;
    int rc;

    *keysLocked = 0;
    rc = fw_simple(TAG_GET_NUM_KEYS, 4, 0, 0, &n);
    if (rc != 0)
        return rc;
    if (n == 0 || n > FW_MAX_KEYS)
        return MBOX_E_FIRMWARE;
    for (id = 1; id <= n; id++) {
        rc = fw_simple(TAG_SET_KEY_STATUS, 8, id, locks, NULL);
        if (rc == 0)
            rc = fw_simple(TAG_GET_KEY_STATUS, 4, id, 0, &status);
        if (rc != 0)
            return rc;
        if ((status & FW_STATUS_ERROR) != 0 || (status & locks) != locks)
            return FWCRYPTO_E_NOT_LOCKED;
        (*keysLocked)++;
    }
    return 0;
}
