/* user_settings.h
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
 * Foundation, 51 Franklin Street, Fifth Floor, Boston, MA 02110-1335, USA
 */

/* wolfSSL and wolfTPM settings for the fwTPM built into an EDK2 SMM driver
 * (x86_64, UEFI firmware, no OS). The C runtime comes from the CryptoPkg
 * CrtLibSupport headers. */

#ifndef WOLFSSL_USER_SETTINGS_H
#define WOLFSSL_USER_SETTINGS_H

/* ---- wolfTPM fwTPM, TPM 2.0 v1.85 (ML-DSA / ML-KEM) ---- */
#define WOLFTPM_FWTPM
/* Journal for NOR flash: bits only cleared between erases */
#define WOLFTPM_FWTPM_NV_APPEND_ONLY
#define WOLFTPM_V185
#define WOLFTPM_SMALL_STACK

/* ---- Platform: UEFI firmware, single threaded, no filesystem ---- */
#define WOLFCRYPT_ONLY
#define SINGLE_THREADED
#define WOLFSSL_SMALL_STACK
#define NO_FILESYSTEM
#define NO_STDIO_FILESYSTEM
#define NO_DEV_RANDOM
#define NO_ASN_TIME
#define NO_ERROR_STRINGS
#define WOLFSSL_ASN_TEMPLATE
#define WOLFSSL_NO_ASM
#define SIZEOF_LONG                 8
#define SIZEOF_LONG_LONG            8

/* The CrtLibSupport limits.h is missing the char/short limits and gives
 * 32-bit long and size_t limits; EDK2 X64 with GCC is LP64. */
#include <limits.h>
#undef  LONG_MAX
#undef  LONG_MIN
#undef  ULONG_MAX
#undef  SIZE_MAX
#define LONG_MAX                    0x7FFFFFFFFFFFFFFFL
#define LONG_MIN                    (-LONG_MAX - 1L)
#define ULONG_MAX                   0xFFFFFFFFFFFFFFFFUL
#define SIZE_MAX                    0xFFFFFFFFFFFFFFFFUL
#ifndef UCHAR_MAX
#define UCHAR_MAX                   255
#endif
#ifndef USHRT_MAX
#define USHRT_MAX                   65535
#endif
#ifndef ULLONG_MAX
#define ULLONG_MAX                  0xFFFFFFFFFFFFFFFFULL
#endif
#ifndef CHAR_BIT
#define CHAR_BIT                    8
#endif

/* Pool memory, which is SMRAM in an SMM driver */
#include <Library/MemoryAllocationLib.h>
#define XMALLOC_OVERRIDE
#define XMALLOC(s, h, t)    ((void)(h), (void)(t), AllocatePool((s)))
#define XFREE(p, h, t)      do { void* xp = (void*)(p); (void)(h); (void)(t); \
                                 if (xp != NULL) FreePool(xp); } while (0)

/* ---- Math: portable C, 64-bit words, sized for RSA up to 4096 ---- */
#define WOLFSSL_SP_MATH_ALL
#define SP_WORD_SIZE                64
#define HAVE___UINT128_T
/* No libgcc in firmware: avoid 128-bit by 64-bit division */
#define WOLFSSL_SP_DIV_WORD_HALF
#define SP_INT_BITS                 4096
#define WOLFSSL_SP_384
#define WOLFSSL_PUBLIC_MP
#define WOLFSSL_KEY_GEN
#define WOLFSSL_NO_DER_TO_PEM

/* ---- RSA ---- */
#define WC_RSA_BLINDING
#define WC_RSA_PSS
#define WC_RSA_NO_PADDING

/* ---- ECC P-256 / P-384 ---- */
#define HAVE_ECC
#define ECC_USER_CURVES
#define HAVE_ECC384
#define ECC_SHAMIR
#define ECC_TIMING_RESISTANT
#define HAVE_ECC_KEY_EXPORT

/* ---- AES (CFB for parameter encryption, GCM, keywrap, CMAC) ---- */
#define HAVE_AESGCM
#define GCM_SMALL
#define HAVE_AES_DECRYPT
#define WOLFSSL_AES_CFB
#define WOLFSSL_AES_DIRECT
#define HAVE_AES_KEYWRAP
#define WOLFSSL_CMAC
/* Table lookups touch every cache line: the OS shares the caches with SMM */
#define WOLFSSL_AES_TOUCH_LINES

/* ---- Hashing: SHA-256 and SHA-384 PCR banks, SHA-3 / SHAKE for PQC ---- */
#define WOLFSSL_SHA384
#define WOLFSSL_SHA512
#define WOLFSSL_SHA3
#define WOLFSSL_SHAKE128
#define WOLFSSL_SHAKE256
#define HAVE_HKDF

/* ---- Post-quantum: all ML-DSA and ML-KEM parameter sets ---- */
#define WOLFSSL_HAVE_MLDSA
#define WOLFSSL_MLDSA_SIGN_SMALL_MEM
#define WOLFSSL_MLDSA_VERIFY_SMALL_MEM
#define WOLFSSL_MLDSA_MAKE_KEY_SMALL_MEM
#define WOLFSSL_HAVE_MLKEM
#define WOLFSSL_MLKEM_SMALL

/* ---- RNG: Hash-DRBG seeded from the platform entropy source (RngLib) ---- */
#define HAVE_HASHDRBG
#define NO_OLD_RNGNAME
#define CUSTOM_RAND_GENERATE_SEED   WolfEdk2GenerateSeed
extern int WolfEdk2GenerateSeed(unsigned char* output, unsigned int sz);

/* ---- wolfCrypt FIPS Ready bundle (WOLFTPM_FIPS_READY=TRUE in the DSC) ---- */
#ifdef WOLFTPM_SMM_FIPS_READY
#define HAVE_FIPS
#define HAVE_FIPS_VERSION           7
#define HAVE_FIPS_VERSION_MAJOR     7
#define HAVE_FIPS_VERSION_MINOR     0
#define HAVE_FIPS_VERSION_PATCH     0
#define WOLFSSL_FIPS_READY
/* No C constructors in SMM: WolfTpmSmm calls fipsEntry() before FWTPM_Init */
#define NO_ATTRIBUTE_CONSTRUCTOR
/* SMM runs one processor at a time: no thread-local FIPS state */
#define NO_THREAD_LS
#define WC_RNG_SEED_CB
#define WOLFSSL_VALIDATE_ECC_IMPORT
#define WOLFSSL_VALIDATE_ECC_KEYGEN
#define WOLFSSL_ECDSA_SET_K
#define HAVE_ECC_CDH
#define WOLFSSL_SHA224
#define HAVE_AES_ECB
#define WOLFSSL_AES_COUNTER
/* For the module version string, which has only %d fields */
#define XSNPRINTF                   AsciiSPrint
#endif

/* ---- Disabled legacy / unused ---- */
#define NO_OLD_TLS
#define NO_DSA
#define NO_DH
#define NO_RC4
#define NO_MD4
#define NO_MD5
#define NO_DES3
#ifndef WOLFTPM_SMM_FIPS_READY
#define NO_PWDBASED
#endif

/* The fwTPM never sleeps (XSLEEP_MS is only used by firmware update) */
#ifndef XSLEEP_MS
#define XSLEEP_MS(ms) do { (void)(ms); } while (0)
#endif

#endif /* WOLFSSL_USER_SETTINGS_H */
