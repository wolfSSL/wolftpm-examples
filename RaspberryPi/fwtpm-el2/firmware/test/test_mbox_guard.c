/* test_mbox_guard.c
 *
 * Host test of the VPU mailbox guard: message checks, the tag allow-list,
 * the bounce and copy-back, and the refused-message path, against a fake
 * mailbox page and fake payload RAM. The test plays the firmware.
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

#define GUEST_BASE      0x3a300000ULL
#define GUEST_SIZE      0x4000U
static uint32_t fakeRam[GUEST_SIZE / 4];
static uint32_t fakeMbox[1024];
static uintptr_t fake_mmio(uint64_t a);
#define EL2_MMIO_ADDR(a)    fake_mmio(a)
#define MBOX_GUEST(a)       (&fakeRam[((a) - GUEST_BASE) / 4])

#include "mmio.c"
#include "mbox_guard.c"

#define MBOX_PAGE       (PLAT_MBOX_BASE & ~0xfffULL)
#define REG(off)        fakeMbox[((PLAT_MBOX_BASE + (off)) - MBOX_PAGE) / 4]

static int failures;

static uintptr_t fake_mmio(uint64_t a)
{
    if (a < MBOX_PAGE || a >= MBOX_PAGE + 4096) {
        fprintf(stderr, "access outside the mailbox page: 0x%llx\n",
            (unsigned long long)a);
        __builtin_trap();
    }
    return (uintptr_t)&fakeMbox[(a - MBOX_PAGE) / 4];
}

/* stubs for what mbox_guard.c uses from the rest of the monitor */
int el2_stage2_trap(uint64_t ipa, el2_trap_fn fn)
{
    (void)ipa;
    (void)fn;
    return 0;
}
int el2_guest_range_ok(uint64_t ipa, uint64_t len)
{
    return ipa >= GUEST_BASE && len <= GUEST_SIZE &&
        ipa - GUEST_BASE <= GUEST_SIZE - len;
}
void el2_dcache_clean(const void *addr, uint64_t len, int inval)
{
    (void)addr;
    (void)len;
    (void)inval;
}
void uart_lock(void) {}
void uart_unlock(void) {}
void uart_puts(const char *s) { (void)s; }
void uart_hex(uint64_t v) { (void)v; }

static void expect(const char *name, int ok)
{
    if (!ok) {
        printf("FAIL %s\n", name);
        failures++;
    }
}

static uint32_t bounceAddr(void)
{
    return (uint32_t)(uintptr_t)mboxBounce | MBOX_CH_PROP;
}

static int post(uint32_t v)
{
    uint64_t x = v;

    REG(MBOX_WRITE) = 0;
    return mbox_mmio_trap(PLAT_MBOX_BASE + MBOX_WRITE, 4, 1, &x);
}

/* The firmware answers: word 1 becomes the status, the value is changed. */
static uint32_t answer(void)
{
    uint64_t x = 0;

    mboxBounce[1] = 0x80000000U;
    if (mboxBounce[0] > 12)
        mboxBounce[5] = 0x12345678U;
    REG(MBOX_READ) = bounceAddr();
    (void)mbox_mmio_trap(PLAT_MBOX_BASE + MBOX_READ, 4, 0, &x);
    return (uint32_t)x;
}

/* one tag with a 4-byte value, then the end tag: 28 bytes */
static void message(uint32_t tag, uint32_t vlen, int endTag)
{
    memset(fakeRam, 0xEE, sizeof(fakeRam));
    fakeRam[0] = 28;
    fakeRam[1] = 0;
    fakeRam[2] = tag;
    fakeRam[3] = vlen;
    fakeRam[4] = 0;
    fakeRam[5] = 0;
    fakeRam[6] = endTag ? 0 : 0x00000001;
}

int main(void)
{
    uint64_t x;

    message(0x00000001, 4, 1);
    expect("allowed message posted", post((uint32_t)GUEST_BASE | 8) == 1 &&
        REG(MBOX_WRITE) == bounceAddr() && mboxBounce[2] == 0x00000001);
    expect("reply returns the guest address", answer() ==
        ((uint32_t)GUEST_BASE | 8));
    expect("response copied back", fakeRam[1] == 0x80000000U &&
        fakeRam[5] == 0x12345678U && fakeRam[7] == 0xEEEEEEEEU);

    message(0x00030010, 4, 1);  /* run VPU code: not on the list */
    expect("unknown tag posted empty", post((uint32_t)GUEST_BASE | 8) == 1 &&
        REG(MBOX_WRITE) == bounceAddr() && mboxBounce[0] == 12 &&
        mboxBounce[2] == 0);
    expect("unknown tag answered", answer() == ((uint32_t)GUEST_BASE | 8));
    expect("unknown tag fails, rest untouched", fakeRam[0] == 28 &&
        fakeRam[1] == MBOX_STATUS_ERR && fakeRam[2] == 0x00030010 &&
        fakeRam[5] == 0);

    message(0x00000001, 20, 1);
    expect("value overrunning the message refused",
        post((uint32_t)GUEST_BASE | 8) == 1 && mboxBounce[0] == 12);
    (void)answer();
    message(0x00000001, 4, 0);
    expect("missing end tag refused", post((uint32_t)GUEST_BASE | 8) == 1 &&
        mboxBounce[0] == 12);
    (void)answer();

    message(0x00000001, 4, 1);
    fakeRam[0] = 8;
    expect("size below 12 dropped", post((uint32_t)GUEST_BASE | 8) == 1 &&
        REG(MBOX_WRITE) == 0 && !mboxPending);
    fakeRam[0] = 30;
    expect("size not a multiple of 4 dropped",
        post((uint32_t)GUEST_BASE | 8) == 1 && REG(MBOX_WRITE) == 0);
    fakeRam[0] = MBOX_MSG_MAX + 4;
    expect("size above the buffer dropped",
        post((uint32_t)GUEST_BASE | 8) == 1 && REG(MBOX_WRITE) == 0);
    fakeRam[0] = GUEST_SIZE;
    expect("message past payload RAM dropped",
        post(((uint32_t)GUEST_BASE + 16) | 8) == 1 && REG(MBOX_WRITE) == 0);
    expect("buffer outside payload RAM dropped",
        post(0x00100008) == 1 && REG(MBOX_WRITE) == 0);
    message(0x00000001, 4, 1);
    expect("other channel dropped", post((uint32_t)GUEST_BASE | 9) == 1 &&
        REG(MBOX_WRITE) == 0);

    expect("first message posted", post((uint32_t)GUEST_BASE | 8) == 1 &&
        mboxPending);
    expect("second message while pending dropped",
        post((uint32_t)GUEST_BASE | 8) == 1 && REG(MBOX_WRITE) == 0);
    (void)answer();
    expect("pending cleared by the reply", !mboxPending);

    REG(MBOX_READ) = 0x11110008;
    x = 0;
    expect("unrelated reply passed through", mbox_mmio_trap(PLAT_MBOX_BASE +
        MBOX_READ, 4, 0, &x) == 1 && x == 0x11110008);
    REG(0x1c) = 0;
    x = 0x5;
    expect("other register written through", mbox_mmio_trap(PLAT_MBOX_BASE +
        0x1c, 4, 1, &x) == 1 && REG(0x1c) == 5);
    x = 0;
    expect("byte access refused", mbox_mmio_trap(PLAT_MBOX_BASE + MBOX_WRITE,
        1, 1, &x) == 0);

    printf("%s: %d failure%s\n", failures ? "FAIL" : "PASS", failures,
        failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
