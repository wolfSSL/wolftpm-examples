/* test_fwcrypto.c
 *
 * Host test of the firmware key access: the HMAC request and the checks on
 * its response, the key lock loop and its read-back, and the last-error
 * query, against a fake mailbox that plays the VPU firmware.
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

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "fwcrypto.c"

static int failures;

/* how the fake firmware behaves */
static int mboxRc;              /* returned instead of answering */
static int noResponseBit;
static uint32_t hmacStatus;
static uint32_t hmacLen = FWCRYPTO_HMAC_SIZE;
static uint32_t hmacValueLen = 8 + FWCRYPTO_HMAC_SIZE;
static uint32_t numKeys;
static int lockTakes[FW_MAX_KEYS + 2];
static uint32_t keyStatus[FW_MAX_KEYS + 2];
static uint32_t lastError;

/* what it saw */
static int calls;
static uint32_t seenKey, seenLen;
static uint8_t seenMsg[FW_HMAC_MSG_MAX];

int rpi_mbox_property(void *msg, uint32_t size)
{
    uint32_t *m = (uint32_t *)msg;
    uint32_t *v = &m[FW_HDR_WORDS];
    uint32_t i, id;

    calls++;
    if (m[0] != size)
        return MBOX_E_ARG;
    if (mboxRc != 0)
        return mboxRc;
    switch (m[2]) {
        case TAG_HMAC_SHA256:
            seenKey = v[1];
            seenLen = v[2];
            memcpy(seenMsg, &v[3], sizeof(seenMsg));
            v[0] = hmacStatus;
            v[1] = hmacLen;
            for (i = 0; i < FWCRYPTO_HMAC_SIZE; i++)
                ((uint8_t *)&v[2])[i] = (uint8_t)(i ^ 0x5a);
            m[4] = hmacValueLen;
            break;
        case TAG_GET_NUM_KEYS:
            v[0] = numKeys;
            m[4] = 4;
            break;
        case TAG_SET_KEY_STATUS:
            id = v[0];
            if (id < FW_MAX_KEYS + 2 && lockTakes[id])
                keyStatus[id] |= v[1];
            m[4] = 8;
            break;
        case TAG_GET_KEY_STATUS:
            id = v[0];
            v[0] = id < FW_MAX_KEYS + 2 ? keyStatus[id] : FW_STATUS_ERROR;
            m[4] = 4;
            break;
        case TAG_GET_LAST_ERROR:
            v[0] = lastError;
            m[4] = 4;
            break;
        default:
            return MBOX_E_FIRMWARE;
    }
    if (!noResponseBit)
        m[4] |= MBOX_TAG_RESPONSE;
    m[1] = MBOX_RESPONSE_OK;
    return 0;
}

#define CHECK(cond, what) do { \
    if (!(cond)) { \
        printf("FAIL: %s\n", what); \
        failures++; \
    } \
} while (0)

static int zeroed(const void *p, size_t n)
{
    const uint8_t *b = (const uint8_t *)p;

    while (n-- > 0) {
        if (*b++ != 0)
            return 0;
    }
    return 1;
}

static void test_hmac(void)
{
    static const uint8_t label[] = "wolfTPM fwTPM RPi NV root v1";
    uint8_t out[FWCRYPTO_HMAC_SIZE], expect[FWCRYPTO_HMAC_SIZE];
    uint8_t big[FW_HMAC_MSG_MAX + 1];
    unsigned int i;
    int c;

    for (i = 0; i < sizeof(expect); i++)
        expect[i] = (uint8_t)(i ^ 0x5a);
    CHECK(rpi_fwcrypto_hmac(FWCRYPTO_KEY_DEVICE, label, sizeof(label) - 1,
        out) == 0, "HMAC succeeds");
    CHECK(seenKey == FWCRYPTO_KEY_DEVICE && seenLen == sizeof(label) - 1 &&
        memcmp(seenMsg, label, sizeof(label) - 1) == 0, "request layout");
    CHECK(memcmp(out, expect, sizeof(out)) == 0, "HMAC copied from response");
    CHECK(zeroed(&fwHmac, sizeof(fwHmac)), "message buffer wiped");

    memset(big, 1, sizeof(big));
    c = calls;
    CHECK(rpi_fwcrypto_hmac(1, big, sizeof(big), out) == MBOX_E_ARG &&
        calls == c, "message too long, not sent");
    CHECK(rpi_fwcrypto_hmac(1, big, FW_HMAC_MSG_MAX, out) == 0,
        "longest message");

    memset(out, 0xee, sizeof(out));
    hmacStatus = FW_STATUS_ERROR | 6;
    CHECK(rpi_fwcrypto_hmac(1, label, 4, out) == MBOX_E_FIRMWARE,
        "firmware error status");
    hmacStatus = 0;
    hmacLen = 16;
    CHECK(rpi_fwcrypto_hmac(1, label, 4, out) == MBOX_E_FIRMWARE,
        "wrong HMAC length");
    hmacLen = FWCRYPTO_HMAC_SIZE;
    hmacValueLen = 8;
    CHECK(rpi_fwcrypto_hmac(1, label, 4, out) == MBOX_E_FIRMWARE,
        "reply without the HMAC");
    hmacValueLen = 8 + FWCRYPTO_HMAC_SIZE - 1;
    CHECK(rpi_fwcrypto_hmac(1, label, 4, out) == MBOX_E_FIRMWARE,
        "reply one byte short");
    hmacValueLen = 8 + FWCRYPTO_HMAC_SIZE;
    noResponseBit = 1;
    CHECK(rpi_fwcrypto_hmac(1, label, 4, out) == MBOX_E_FIRMWARE,
        "no response bit");
    noResponseBit = 0;
    mboxRc = MBOX_E_TIMEOUT;
    CHECK(rpi_fwcrypto_hmac(1, label, 4, out) == MBOX_E_TIMEOUT,
        "mailbox timeout");
    mboxRc = 0;
    for (i = 0; i < sizeof(out); i++)
        CHECK(out[i] == 0xee, "output untouched on failure");
    CHECK(zeroed(&fwHmac, sizeof(fwHmac)), "wiped after a failure");
}

static void test_locks(void)
{
    uint32_t n;
    int i;

    numKeys = 2;
    lockTakes[1] = lockTakes[2] = 1;
    CHECK(rpi_fwcrypto_lock_all(FWCRYPTO_LOCK_ALL, &n) == 0 && n == 2,
        "both keys locked");
    CHECK((keyStatus[1] & FWCRYPTO_LOCK_ALL) == FWCRYPTO_LOCK_ALL &&
        (keyStatus[2] & FWCRYPTO_LOCK_ALL) == FWCRYPTO_LOCK_ALL,
        "every lock requested");

    memset(keyStatus, 0, sizeof(keyStatus));
    lockTakes[2] = 0;
    CHECK(rpi_fwcrypto_lock_all(FWCRYPTO_LOCK_ALL, &n) ==
        FWCRYPTO_E_NOT_LOCKED && n == 1, "a lock that does not take");

    memset(keyStatus, 0, sizeof(keyStatus));
    lockTakes[1] = lockTakes[2] = 1;
    CHECK(rpi_fwcrypto_lock_all(FWCRYPTO_LOCK_ALL, &n) == 0, "locks again");
    /* only the read lock holds, as on a bootloader before 2026-06-17 */
    keyStatus[1] = FWCRYPTO_READ_LOCKED;
    lockTakes[1] = 0;
    CHECK(rpi_fwcrypto_lock_all(FWCRYPTO_LOCK_ALL, &n) ==
        FWCRYPTO_E_NOT_LOCKED && n == 0, "read lock only");

    for (i = 0; i < FW_MAX_KEYS + 2; i++) {
        lockTakes[i] = 1;
        keyStatus[i] = 0;
    }
    keyStatus[1] = FW_STATUS_ERROR | FWCRYPTO_LOCK_ALL;
    CHECK(rpi_fwcrypto_lock_all(FWCRYPTO_LOCK_ALL, &n) ==
        FWCRYPTO_E_NOT_LOCKED, "key status error");
    keyStatus[1] = 0;

    numKeys = 0;
    CHECK(rpi_fwcrypto_lock_all(FWCRYPTO_LOCK_ALL, &n) == MBOX_E_FIRMWARE,
        "no keys");
    numKeys = FW_MAX_KEYS + 1;
    CHECK(rpi_fwcrypto_lock_all(FWCRYPTO_LOCK_ALL, &n) == MBOX_E_FIRMWARE,
        "too many keys");
    numKeys = FW_MAX_KEYS;
    CHECK(rpi_fwcrypto_lock_all(FWCRYPTO_LOCK_ALL, &n) == 0 &&
        n == FW_MAX_KEYS, "sixteen keys");

    noResponseBit = 1;
    CHECK(rpi_fwcrypto_lock_all(FWCRYPTO_LOCK_ALL, &n) == MBOX_E_FIRMWARE &&
        n == 0, "no response bit");
    noResponseBit = 0;
    mboxRc = MBOX_E_TIMEOUT;
    CHECK(rpi_fwcrypto_lock_all(FWCRYPTO_LOCK_ALL, &n) == MBOX_E_TIMEOUT,
        "mailbox timeout");
    mboxRc = 0;
}

static void test_last_error(void)
{
    lastError = FWCRYPTO_ERR_KEY_NOT_SET;
    CHECK(rpi_fwcrypto_last_error() == FWCRYPTO_ERR_KEY_NOT_SET,
        "last error");
    mboxRc = MBOX_E_TIMEOUT;
    CHECK(rpi_fwcrypto_last_error() == FWCRYPTO_ERR_UNKNOWN,
        "last error unknown on failure");
    mboxRc = 0;
}

int main(void)
{
    test_hmac();
    test_locks();
    test_last_error();
    if (failures != 0) {
        printf("test_fwcrypto: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_fwcrypto: PASS\n");
    return 0;
}
