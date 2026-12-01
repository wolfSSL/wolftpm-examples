/* mbox_guard.c
 *
 * Polices Linux's use of the VPU mailbox. The VPU firmware reads a property
 * message from the bus address Linux writes to the mailbox and writes its
 * response back there, with access to all of memory: aimed at the monitor,
 * it would overwrite it. The mailbox page is unmapped in stage 2. A property
 * message (channel 8) in payload RAM is copied into a buffer of the
 * monitor's, the firmware is handed that buffer, and the response is copied
 * back when Linux reads it from the mailbox. Other channels are dropped.
 *
 * Only the property tags Raspberry Pi OS was seen to use are passed: firmware
 * and board information, clocks, power domains, voltages, the RTC, throttling,
 * reboot notification and vcgencmd. Tags that name other memory (running VPU
 * code, GPU memory, VCHIQ and framebuffer setup) are not among them. A
 * message with any other tag reaches the firmware empty, and Linux gets the
 * firmware's error status back.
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

#include "platform.h"
#include "el2.h"
#include "mbox.h"
#include "mbox_guard.h"
#include "uart.h"

#define MBOX_READ       0x00
#define MBOX_WRITE      0x20
#define MBOX_CH_MASK    0xfU
#define MBOX_CH_PROP    8U
#define MBOX_MSG_MAX    8192U   /* vcgencmd sends 4124 bytes */
#define MBOX_STATUS_ERR 0x80000001U

static uint32_t mboxBounce[MBOX_MSG_MAX / 4] __attribute__((aligned(64)));
static uint64_t mboxGuest;
static uint32_t mboxSize;
static int mboxPending;
static volatile char mboxLock;
static unsigned int mboxDropped;
static int mboxRefused;
static unsigned int mboxRefusedLog;

static const uint32_t mboxAllowed[] = {
    0x00000001, 0x00000002, 0x00000003,             /* firmware revision */
    0x00010007,                                     /* board information */
    0x00028001,                                     /* set power state */
    0x00030001, 0x00030002, 0x00030004, 0x00030007, /* clock queries */
    0x00038001, 0x00038002,                         /* clock state, rate */
    0x00030030, 0x00030046, 0x00030048, 0x00030066, 0x00030097,
    0x00030080,                                     /* vcgencmd */
    0x00030087, 0x00038087,                         /* RTC registers */
    0x00038064,
#ifdef PLAT_MBOX_GPIO_TAGS
    0x00030041, 0x00038041, 0x00030043, 0x00038043, /* expander GPIOs */
#endif
};

/* The host test redirects payload memory to a fake RAM. */
#ifndef MBOX_GUEST
#define MBOX_GUEST(a)   ((volatile uint32_t *)(uintptr_t)(a))
#endif
#define MBOX0_STATUS    0x18
#define MBOX_EMPTY      0x40000000U

static inline uint32_t mbox_rd(uint32_t off)
{
    return (uint32_t)el2_mmio_pass(PLAT_MBOX_BASE + off, 4, 0, 0);
}

static inline void mbox_wr(uint32_t off, uint32_t v)
{
    (void)el2_mmio_pass(PLAT_MBOX_BASE + off, 4, 1, v);
}

static void drop(const char *why, uint32_t v)
{
    if (__atomic_fetch_add(&mboxDropped, 1, __ATOMIC_RELAXED) >= 8)
        return;
    uart_lock();
    uart_puts("el2: mailbox write ");
    uart_hex(v);
    uart_puts(" dropped: ");
    uart_puts(why);
    uart_puts("\n");
    uart_unlock();
}

/* 1 when every tag up to the end tag is on the list and fits the message */
static int tags_allowed(uint32_t size, uint32_t *bad)
{
    uint32_t off = 8, tag, vlen;
    size_t i;

    while (off + 4 <= size) {
        tag = mboxBounce[off / 4];
        if (tag == 0)
            return 1;
        if (off + 12 > size)
            break;
        vlen = mboxBounce[off / 4 + 1];
        for (i = 0; i < sizeof(mboxAllowed) / sizeof(mboxAllowed[0]); i++) {
            if (mboxAllowed[i] == tag)
                break;
        }
        *bad = tag;
        if (i == sizeof(mboxAllowed) / sizeof(mboxAllowed[0]) ||
                vlen > size - off - 12)
            return 0;
        off += 12 + ((vlen + 3) & ~3U);
    }
    *bad = 0;
    return 0;
}

/* Linux writes a message address; hand the firmware a copy instead. */
static void mbox_post(uint32_t v)
{
    uint64_t addr = (uint64_t)(v & ~MBOX_CH_MASK) - PLAT_MBOX_BUS_ALIAS;
    volatile uint32_t *g;
    uint32_t size, i, bad = 0;

    if ((v & MBOX_CH_MASK) != MBOX_CH_PROP) {
        drop("not the property channel", v);
        return;
    }
#if PLAT_MBOX_BUS_ALIAS != 0
    if ((v & ~MBOX_CH_MASK) < PLAT_MBOX_BUS_ALIAS) {
        drop("not a bus address", v);
        return;
    }
#endif
    if (mboxPending) {
        drop("another message is pending", v);
        return;
    }
    if (!el2_guest_range_ok(addr, 12)) {
        drop("buffer not in payload RAM", v);
        return;
    }
    el2_dcache_clean((const void *)(uintptr_t)addr, 12, 1);
    g = MBOX_GUEST(addr);
    size = g[0];
    if (size < 12 || size > MBOX_MSG_MAX || (size & 3) != 0 ||
            !el2_guest_range_ok(addr, size)) {
        drop("bad message size", v);
        return;
    }
    el2_dcache_clean((const void *)(uintptr_t)addr, size, 1);
    for (i = 0; i < size / 4; i++)
        mboxBounce[i] = g[i];
    /* the copy is what the firmware sees, whatever Linux changes now */
    mboxBounce[0] = size;
    mboxRefused = !tags_allowed(size, &bad);
    if (mboxRefused) {
        if (mboxRefusedLog++ < 8) {
            uart_lock();
            uart_puts("el2: mailbox tag ");
            uart_hex(bad);
            uart_puts(" refused\n");
            uart_unlock();
        }
        /* still a request, so Linux gets its interrupt and response */
        mboxBounce[0] = 12;
        mboxBounce[1] = 0;
        mboxBounce[2] = 0;
        size = 12;
    }
    el2_dcache_clean(mboxBounce, size, 1);
    mboxGuest = addr;
    mboxSize = size;
    mboxPending = 1;
    mbox_wr(MBOX_WRITE, ((uint32_t)(uintptr_t)mboxBounce +
        PLAT_MBOX_BUS_ALIAS) | MBOX_CH_PROP);
}

/* Linux reads a response; copy it from the monitor's buffer to Linux's. */
static uint32_t mbox_take(void)
{
    uint32_t v = mbox_rd(MBOX_READ);
    volatile uint32_t *g;
    uint32_t i;

    if (!mboxPending || v != (((uint32_t)(uintptr_t)mboxBounce +
            PLAT_MBOX_BUS_ALIAS) | MBOX_CH_PROP))
        return v;
    el2_dcache_clean(mboxBounce, mboxSize, 1);
    g = MBOX_GUEST(mboxGuest);
    if (mboxRefused) {
        g[1] = MBOX_STATUS_ERR;
    }
    else {
        for (i = 0; i < mboxSize / 4; i++)
            g[i] = mboxBounce[i];
    }
    el2_dcache_clean((const void *)(uintptr_t)mboxGuest, mboxSize, 1);
    mboxPending = 0;
    return ((uint32_t)mboxGuest + PLAT_MBOX_BUS_ALIAS) | MBOX_CH_PROP;
}

static int mbox_mmio_trap(uint64_t ipa, unsigned int size, int write,
    uint64_t *val)
{
    uint64_t off = ipa - PLAT_MBOX_BASE;

    /* only 32-bit accesses, as Linux's driver makes */
    if (size != 4)
        return 0;
    while (__atomic_test_and_set(&mboxLock, __ATOMIC_ACQUIRE))
        ;
    if (write && off == MBOX_WRITE)
        mbox_post((uint32_t)*val);
    else if (!write && off == MBOX_READ)
        *val = mbox_take();
    else
        *val = el2_mmio_pass(ipa, 4, write, *val);
    __atomic_clear(&mboxLock, __ATOMIC_RELEASE);
    return 1;
}

int rpi_mbox_guard_init(void)
{
    int n = 0;

    /* a late reply to a request of the monitor's must not reach Linux */
    while ((mbox_rd(MBOX0_STATUS) & MBOX_EMPTY) == 0 && n++ < 64)
        (void)mbox_rd(MBOX_READ);
    return el2_stage2_trap(PLAT_MBOX_BASE, mbox_mmio_trap);
}
