/* mbox.c
 *
 * Polled client of the VPU firmware's mailbox property interface, for the
 * monitor's own use before the payload starts. The payload's driver uses the
 * same mailbox afterwards; nothing here runs then.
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

#include "platform.h"
#include "el2.h"
#include "mbox.h"
#include "timer.h"

#define MBOX_READ       0x00
#define MBOX0_STATUS    0x18
#define MBOX1_WRITE     0x20
#define MBOX1_STATUS    0x38
#define MBOX_FULL       0x80000000U
#define MBOX_EMPTY      0x40000000U
#define MBOX_CH_PROP    8U
#define MBOX_TIMEOUT_MS 1000U

/* After a timeout the firmware may still write a late response into the
 * message buffer, so the monitor makes no further request. */
static int mboxFailed;

static inline uint32_t mbox_rd(uint32_t off)
{
    return *(volatile uint32_t *)(uintptr_t)(PLAT_MBOX_BASE + off);
}

static inline void mbox_wr(uint32_t off, uint32_t v)
{
    *(volatile uint32_t *)(uintptr_t)(PLAT_MBOX_BASE + off) = v;
}

int rpi_mbox_property(void *msg, uint32_t size)
{
    uint32_t *m = (uint32_t *)msg;
    uint64_t addr = (uint64_t)(uintptr_t)msg + PLAT_MBOX_BUS_ALIAS;
    uint64_t start;
    uint32_t v;
    int n;

    /* The firmware takes a 32-bit, 16-byte aligned bus address. */
    if ((addr & 0xf) != 0 || addr > 0xffffffffULL || size < 12 ||
            m[0] != size)
        return MBOX_E_ARG;
    if (mboxFailed)
        return MBOX_E_TIMEOUT;

    el2_dcache_clean(msg, size, 1);
    start = rpi_millis();
    for (n = 0; (mbox_rd(MBOX0_STATUS) & MBOX_EMPTY) == 0 && n < 64; n++)
        (void)mbox_rd(MBOX_READ);
    while ((mbox_rd(MBOX1_STATUS) & MBOX_FULL) != 0) {
        if (rpi_millis() - start > MBOX_TIMEOUT_MS) {
            mboxFailed = 1;
            return MBOX_E_TIMEOUT;
        }
    }
    mbox_wr(MBOX1_WRITE, (uint32_t)addr | MBOX_CH_PROP);
    for (;;) {
        if ((mbox_rd(MBOX0_STATUS) & MBOX_EMPTY) == 0) {
            v = mbox_rd(MBOX_READ);
            if (v == ((uint32_t)addr | MBOX_CH_PROP))
                break;
        }
        /* other replies arriving must not hold the core here either */
        if (rpi_millis() - start > MBOX_TIMEOUT_MS) {
            mboxFailed = 1;
            return MBOX_E_TIMEOUT;
        }
    }
    el2_dcache_clean(msg, size, 1);
    return (m[1] == MBOX_RESPONSE_OK) ? 0 : MBOX_E_FIRMWARE;
}
