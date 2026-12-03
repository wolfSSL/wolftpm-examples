/* mmio.c
 *
 * Emulation of a payload's data access to a trapped device page: decodes the
 * syndrome, hands the access to the page's handler and completes a load.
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

#include "el2.h"

/* The host tests redirect device accesses to fake pages. */
#ifndef EL2_MMIO_ADDR
#define EL2_MMIO_ADDR(a)    ((uintptr_t)(a))
#endif

#define ESR_ISV             (1ULL << 24)
#define ESR_SAS(esr)        (((esr) >> 22) & 0x3)
#define ESR_SSE             (1ULL << 21)
#define ESR_SRT(esr)        (((esr) >> 16) & 0x1f)
#define ESR_SF              (1ULL << 15)
#define ESR_WNR             (1ULL << 6)

uint64_t el2_mmio_pass(uint64_t a, unsigned int size, int write, uint64_t v)
{
    uintptr_t p = EL2_MMIO_ADDR(a);

    switch (size) {
        case 1:
            if (write) *(volatile uint8_t *)p = (uint8_t)v;
            else v = *(volatile uint8_t *)p;
            break;
        case 2:
            if (write) *(volatile uint16_t *)p = (uint16_t)v;
            else v = *(volatile uint16_t *)p;
            break;
        case 4:
            if (write) *(volatile uint32_t *)p = (uint32_t)v;
            else v = *(volatile uint32_t *)p;
            break;
        default:
            if (write) *(volatile uint64_t *)p = v;
            else v = *(volatile uint64_t *)p;
            break;
    }
    return v;
}

int el2_mmio_emulate(struct el2_regs *r, uint64_t esr, uint64_t ipa,
    el2_trap_fn fn)
{
    unsigned int sas = (unsigned int)ESR_SAS(esr);
    unsigned int srt = (unsigned int)ESR_SRT(esr);
    unsigned int bits = 8U << sas;
    int write = (esr & ESR_WNR) != 0;
    uint64_t v = 0;

    /* ISV clear: a load/store pair or writeback form, not emulated.
     * Misaligned: would fault on Device memory at EL2. */
    if ((esr & ESR_ISV) == 0 || (ipa & ((1ULL << sas) - 1)) != 0)
        return 0;
    if (write && srt != 31)
        v = r->x[srt];
    if (!fn(ipa, 1U << sas, write, &v))
        return 0;
    if (!write && srt != 31) {
        if ((esr & ESR_SSE) != 0 && bits < 64 && ((v >> (bits - 1)) & 1))
            v |= ~0ULL << bits;
        if ((esr & ESR_SF) == 0)
            v &= 0xffffffffULL;
        r->x[srt] = v;
    }
    return 1;
}
