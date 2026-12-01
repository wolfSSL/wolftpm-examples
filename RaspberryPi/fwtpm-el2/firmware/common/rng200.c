/* rng200.c
 *
 * wolfCrypt DRBG seed from the SoC RNG200 hardware TRNG (iproc-rng200),
 * registered through CUSTOM_RAND_GENERATE_SEED in user_settings.h. The RNG200
 * runs SP800-90B startup and continuous health tests in hardware; a reported
 * failure refuses the seed.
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
#include <wolfssl/wolfcrypt/memory.h>

#include <stdint.h>

#include "platform.h"

#define RNG_REG(off) ((volatile uint32_t *)(PLAT_RNG_BASE + (off)))
#define RNG_CTRL            RNG_REG(0x00)
#define RNG_SOFT_RESET      RNG_REG(0x04)
#define RNG_RBG_SOFT_RESET  RNG_REG(0x08)
#define RNG_TOTAL_BITS      RNG_REG(0x0c)
#define RNG_BITS_THRESHOLD  RNG_REG(0x10)
#define RNG_INT_STATUS      RNG_REG(0x18)
#define RNG_FIFO_DATA       RNG_REG(0x20)
#define RNG_FIFO_COUNT      RNG_REG(0x24)
#define RNG_CTRL_RBGEN      0x00000001U
#define RNG_INT_HEALTH_FAIL 0x80000020U /* master fail lockout, NIST fail */

/* Spin count, not a time: it only stops a wedged core from hanging the seed. */
#define RNG_FIFO_WAIT_ITERS 200000000U

int rpi_rng_seed(unsigned char* output, unsigned int sz);

int rpi_rng_seed(unsigned char* output, unsigned int sz)
{
    static int rngReady = 0;
    unsigned int pos = 0;
    unsigned int guard, n, i;
    uint32_t word;

    if (output == NULL)
        return -1;
    if (!rngReady) {
#ifdef PLAT_RNG_SHARED
        /* as Linux's bcm2711 init: enable once, discard the first bits */
        if ((*RNG_CTRL & 0x1fffU) == 0) {
            *RNG_BITS_THRESHOLD = 0x40000;
            *RNG_FIFO_COUNT = 2U << 8;
            *RNG_CTRL = (0x3U << 13) | 0x1fffU;
        }
        guard = 0;
        while (*RNG_TOTAL_BITS <= 16) {
            if (++guard > RNG_FIFO_WAIT_ITERS)
                return -1;
        }
#else
        *RNG_CTRL = 0;
        *RNG_RBG_SOFT_RESET = 1;
        *RNG_RBG_SOFT_RESET = 0;
        *RNG_SOFT_RESET = 1;
        *RNG_SOFT_RESET = 0;
        *RNG_INT_STATUS = 0xFFFFFFFFU;
        *RNG_CTRL = RNG_CTRL_RBGEN;
#endif
    }
    while (pos < sz) {
        if ((*RNG_INT_STATUS & RNG_INT_HEALTH_FAIL) != 0) {
#ifndef PLAT_RNG_SHARED
            *RNG_CTRL = 0;
#endif
            rngReady = 0;
            return -1;
        }
        guard = 0;
        while ((*RNG_FIFO_COUNT & 0xFF) == 0) {
            if (++guard > RNG_FIFO_WAIT_ITERS)
                return -1;
        }
        word = *RNG_FIFO_DATA;
        rngReady = 1;
        n = ((sz - pos) < sizeof(word)) ? (sz - pos) : (unsigned int)sizeof(word);
        for (i = 0; i < n; i++)
            output[pos++] = (unsigned char)(word >> (i * 8));
        wc_ForceZero(&word, sizeof(word));
    }
    return 0;
}
