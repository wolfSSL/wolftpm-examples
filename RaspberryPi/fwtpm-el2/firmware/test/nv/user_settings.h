/* user_settings.h
 *
 * wolfCrypt configuration for the host test of the NV sealing code
 * (test_nv.c): AES-GCM, HKDF-SHA256 and the hash DRBG only.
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

#ifndef TEST_NV_USER_SETTINGS_H
#define TEST_NV_USER_SETTINGS_H

#define WOLFCRYPT_ONLY
#define HAVE_AESGCM
#define HAVE_HKDF
#define WOLFSSL_AES_256
#define NO_RSA
#define NO_DH
#define NO_DSA
#define NO_DES3
#define NO_MD4
#define NO_MD5
#define NO_SHA
#define NO_ASN
#define NO_CERTS
#define NO_PWDBASED
#define NO_SIG_WRAPPER
#define WOLFSSL_NO_MATH
#define NO_BIG_INT
#define NO_ERROR_STRINGS

#define WOLFTPM_FWTPM
#define WOLFTPM2_NO_HEAP

#endif /* TEST_NV_USER_SETTINGS_H */
