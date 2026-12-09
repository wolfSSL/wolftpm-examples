/* user_settings.h
 *
 * wolfCrypt and wolfTPM configuration for the fwTPM in the Raspberry Pi EL2
 * monitor: RSA, ECC P-256/P-384, ML-DSA and ML-KEM (TPM 2.0 v1.85). NV is
 * wolfTPM's sealed RAM journal (src/fwtpm/ports/hvc), or none with NV=0.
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

#ifndef WOLFSSL_USER_SETTINGS_H
#define WOLFSSL_USER_SETTINGS_H

#ifdef __cplusplus
extern "C" {
#endif

/* ---- wolfTPM ---- */
#ifdef FWTPM_SELFTEST_CLIENT
/* The boot self-test is a wolfTPM client in the same image. WOLFTPM_FWTPM
 * selects the server side of the sources both share, so the client objects
 * are compiled apart from it (see the Makefile) and reach the fwTPM through
 * a callback that carries one whole command. */
#define WOLFTPM_USER_TRANSPORT
#else
#define WOLFTPM_FWTPM
#ifndef RPI_NV
/* Volatile: seeds, hierarchy auth and keys are regenerated at every boot. */
#define FWTPM_NO_NV
#endif
/* Loaded-object slots. The default of 3 is tight for a Linux client that
 * does not go through the kernel's resource manager. */
#define FWTPM_MAX_OBJECTS           8
#endif
#define WOLFTPM_SMALL_STACK
#define WOLFTPM_V185

#ifndef __ASSEMBLER__
extern void rpi_delay_ms(unsigned int ms);
extern int rpi_rng_seed(unsigned char* output, unsigned int sz);
#endif
#define XSLEEP_MS(ms) rpi_delay_ms((unsigned int)(ms))

/* ---- Platform (bare-metal AArch64, newlib) ---- */
#define WOLFCRYPT_ONLY
#define SINGLE_THREADED
#define WOLFSSL_SMALL_STACK
#define WOLFSSL_USER_IO
#define WOLFSSL_NO_SOCK
#define NO_FILESYSTEM
#define NO_MAIN_DRIVER
#define NO_WRITEV
#define NO_ASN_TIME                 /* no RTC */
#define WOLFSSL_ASN_TEMPLATE

/* ---- Math: single precision with AArch64 assembly ---- */
#define WOLFSSL_SP_MATH_ALL
#define SP_WORD_SIZE                64
#define HAVE___UINT128_T
#define WOLFSSL_SP_ARM64
#define WOLFSSL_SP_ARM64_ASM
#define WOLFSSL_HAVE_SP_RSA
#define WOLFSSL_SP_4096
#define SP_INT_BITS                 4096 /* RSA up to 4096 bits */
#define WOLFSSL_HAVE_SP_ECC
#define WOLFSSL_SP_384
#define WOLFSSL_PUBLIC_MP
#define WOLFSSL_KEY_GEN

/* ---- Small code: 0.52 MB instead of 1.21 MB of text; ECC and post-quantum
 * commands take 1.3-3 times longer, all still about 1 ms or less ---- */
#define WOLFSSL_SP_SMALL
#define WOLFSSL_MLDSA_SMALL
#define WOLFSSL_MLDSA_NO_LARGE_CODE
#define WOLFSSL_MLKEM_SMALL
#define WOLFSSL_MLKEM_NO_LARGE_CODE
#define WOLFSSL_SHA3_SMALL
#define USE_SLOW_SHA256
#define USE_SLOW_SHA512
#define WOLFSSL_AES_SMALL_TABLES
#define GCM_SMALL

/* ---- RSA ---- */
#define WC_RSA_BLINDING
#define WC_RSA_PSS
#define WC_RSA_NO_PADDING

/* ---- ECC P-256 / P-384 ---- */
#define HAVE_ECC
#define ECC_USER_CURVES
#undef  NO_ECC256
#define HAVE_ECC384
#define ECC_SHAMIR
#define ECC_TIMING_RESISTANT
#define HAVE_ECC_KEY_EXPORT

/* ---- AES ---- */
#define HAVE_AESGCM
#define HAVE_AES_DECRYPT
#define WOLFSSL_AES_CFB
#define WOLFSSL_AES_DIRECT
#define HAVE_AES_KEYWRAP
#define WOLFSSL_CMAC

/* ---- Hashing (SHA-1 kept: RSA OAEP MGF1 default) ---- */
#define WOLFSSL_SHA384
#define WOLFSSL_SHA512
#define WOLFSSL_SHA3
#define WOLFSSL_SHAKE128
#define WOLFSSL_SHAKE256
#define HAVE_HKDF
#define HAVE_HMAC

/* ---- Post-quantum (TPM 2.0 v1.85) ---- */
#define WOLFSSL_HAVE_MLDSA
#define WOLFSSL_HAVE_MLKEM
#define WOLFSSL_WC_MLKEM

/* ---- RNG: Hash-DRBG seeded from the RNG200 hardware TRNG ---- */
#define HAVE_HASHDRBG
#define NO_DEV_RANDOM
#define NO_OLD_RNGNAME
#define CUSTOM_RAND_GENERATE_SEED   rpi_rng_seed

/* ---- Disabled legacy/unused ---- */
#define NO_OLD_TLS
#define NO_DSA
#define NO_DH
#define NO_RC4
#define NO_MD4
#define NO_MD5
#define NO_DES3
#define NO_PSK
#define NO_PWDBASED
#define NO_PKCS12
#define NO_SESSION_CACHE

#ifdef __cplusplus
}
#endif

#endif /* WOLFSSL_USER_SETTINGS_H */
