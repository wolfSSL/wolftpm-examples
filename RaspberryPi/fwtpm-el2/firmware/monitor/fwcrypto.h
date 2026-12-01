/* fwcrypto.h
 *
 * VPU firmware crypto service on the OTP device private key.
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

#ifndef RPI_FWCRYPTO_H
#define RPI_FWCRYPTO_H

#include <stdint.h>

#define FWCRYPTO_HMAC_SIZE      32
#define FWCRYPTO_KEY_DEVICE     1   /* the OTP device private key */

/* Key status lock bits; set until the next reset. */
#define FWCRYPTO_READ_LOCKED    (1U << 8)
#define FWCRYPTO_GEN_LOCKED     (1U << 9)
#define FWCRYPTO_SIGN_LOCKED    (1U << 10)
#define FWCRYPTO_HMAC_LOCKED    (1U << 11)
#define FWCRYPTO_USAGE_LOCKED   (1U << 12)
#define FWCRYPTO_LOCK_ALL       0x1f00U

/* Firmware error codes (last error) */
#define FWCRYPTO_ERR_UNKNOWN    1U
#define FWCRYPTO_ERR_KEY_NOT_SET 6U /* the OTP key is all zeros */

#define FWCRYPTO_E_NOT_LOCKED   (-10)

/* HMAC-SHA256 keyed with firmware key keyId over msg (at most 64 bytes). */
int rpi_fwcrypto_hmac(uint32_t keyId, const uint8_t *msg, uint32_t len,
    uint8_t out[FWCRYPTO_HMAC_SIZE]);

/* Set locks on every firmware key and read the status back. Fails with
 * FWCRYPTO_E_NOT_LOCKED when a lock did not take (bootloader too old). */
int rpi_fwcrypto_lock_all(uint32_t locks, uint32_t *keysLocked);

uint32_t rpi_fwcrypto_last_error(void);

#endif /* RPI_FWCRYPTO_H */
