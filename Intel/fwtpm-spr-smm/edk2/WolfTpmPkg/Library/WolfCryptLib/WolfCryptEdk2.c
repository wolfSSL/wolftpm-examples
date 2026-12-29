/* WolfCryptEdk2.c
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

/* UEFI glue for wolfCrypt: the DRBG seed source and the C library functions
 * that CrtLibSupport declares but does not provide. */

#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/RngLib.h>

#include <user_settings.h>
#include <stdio.h>
#include <wolfssl/wolfcrypt/types.h>
#include <wolfssl/wolfcrypt/error-crypt.h>
#include <wolfssl/wolfcrypt/memory.h>

/* Firmware has no stdio: the output of wolfCrypt and wolfTPM is dropped */
FILE* stderr = NULL;

int fprintf(FILE* f, const char* fmt, ...)
{
    (void)f;
    (void)fmt;
    return 0;
}

int printf(const char* fmt, ...)
{
    (void)fmt;
    return 0;
}

int WolfEdk2GenerateSeed(unsigned char* output, unsigned int sz)
{
    UINT64 r;
    unsigned int n;
    int ret = 0;

    while (sz > 0) {
        if (!GetRandomNumber64(&r)) {
            ret = RNG_FAILURE_E;
            break;
        }
        n = (sz < sizeof(r)) ? sz : (unsigned int)sizeof(r);
        XMEMCPY(output, &r, n);
        output += n;
        sz -= n;
    }
    wc_ForceZero(&r, sizeof(r));
    return ret;
}
