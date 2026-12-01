/* test_pcie_guard.c
 *
 * Host test of the PCIe inbound window guard (firmware/common/pcie_guard.c):
 * the trap emulation runs against fake register pages, and every access the
 * payload could make to a window register is checked against the policy.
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

#define EL2_MMIO_ADDR(a)    fake_mmio(a)
static uintptr_t fake_mmio(uint64_t a);

#include "mmio.c"
#include "pcie_guard.c"

static uint8_t fakePage[PCIE_NUM][4096] __attribute__((aligned(8)));
static int failures;

static uintptr_t fake_mmio(uint64_t a)
{
    int c;

    for (c = 0; c < PCIE_NUM; c++) {
        if (a >= pcieBase[c] + PCIE_GUARD_PAGE &&
                a < pcieBase[c] + PCIE_GUARD_PAGE + 4096)
            return (uintptr_t)&fakePage[c][a - pcieBase[c] - PCIE_GUARD_PAGE];
    }
    fprintf(stderr, "access outside the guard pages: 0x%llx\n",
        (unsigned long long)a);
    __builtin_trap();
}

/* stubs for what pcie_guard.c uses from the rest of the monitor */
static int trapped[PCIE_NUM], hidden[PCIE_NUM];
int el2_stage2_trap(uint64_t ipa, el2_trap_fn fn)
{
    int c;

    (void)fn;
    for (c = 0; c < PCIE_NUM; c++) {
        if (ipa == pcieBase[c] + PCIE_GUARD_PAGE)
            trapped[c]++;
    }
    return 0;
}
int el2_stage2_hide(uint64_t ipa, uint64_t len)
{
    int c;

    for (c = 0; c < PCIE_NUM; c++) {
        if (ipa == pcieBase[c] && len == PCIE_BLOCK_SIZE)
            hidden[c]++;
    }
    return 0;
}
/* every controller node exists, without a status, except missingNode, and
 * disabledNode has status "disabled" */
static const char *missingNode = "";
static const char *disabledNode = "";
static uint8_t fakeReg[16];
static uint8_t fakeDisabled[] = "disabled";
uint8_t *fdt_find_prop_path(void *fdt, const char *path, const char *prop,
    uint32_t *len)
{
    (void)fdt;
    if (strcmp(path, missingNode) == 0)
        return NULL;
    if (strcmp(prop, "status") == 0 && strcmp(path, disabledNode) == 0) {
        *len = sizeof(fakeDisabled);
        return fakeDisabled;
    }
    if (strcmp(prop, "reg") != 0)
        return NULL;
    *len = sizeof(fakeReg);
    return fakeReg;
}
void uart_lock(void) {}
void uart_unlock(void) {}
void uart_puts(const char *s) { (void)s; }
void uart_dec(uint64_t v) { (void)v; }
void uart_hex(uint64_t v) { (void)v; }

static void expect(const char *name, int ok)
{
    if (!ok) {
        printf("FAIL %s\n", name);
        failures++;
    }
}

static uint32_t hw32(int c, uint32_t off)
{
    uint32_t v;

    memcpy(&v, &fakePage[c][off - PCIE_GUARD_PAGE], 4);
    return v;
}

/* One trapped access by the payload. Returns 1 when emulated. */
static int access(int c, uint32_t off, unsigned int size, int write,
    uint64_t *val, int signExt, int sf)
{
    struct el2_regs r;
    unsigned int sas = (size == 1) ? 0 : (size == 2) ? 1 : (size == 4) ? 2 : 3;
    uint64_t esr = ESR_ISV | ((uint64_t)sas << 22) | (5ULL << 16) |
        (sf ? ESR_SF : 0) | (signExt ? ESR_SSE : 0) |
        (write ? ESR_WNR : 0);
    int rc;

    memset(&r, 0, sizeof(r));
    r.x[5] = *val;
    rc = el2_mmio_emulate(&r, esr, pcieBase[c] + off, pcie_mmio_trap);
    if (!write)
        *val = r.x[5];
    return rc;
}

static int wr32(int c, uint32_t off, uint32_t v)
{
    uint64_t x = v;

    return access(c, off, 4, 1, &x, 0, 0);
}

static uint32_t rd32(int c, uint32_t off)
{
    uint64_t x = 0;

    (void)access(c, off, 4, 0, &x, 0, 0);
    return (uint32_t)x;
}

/* Program window win (0-based) the way the Linux driver does. */
static void program(int c, int win, uint64_t pcie, uint32_t enc, uint64_t cpu)
{
    wr32(c, reg_offset(win, REG_RC_LO), (uint32_t)pcie | enc);
    wr32(c, reg_offset(win, REG_RC_HI), (uint32_t)(pcie >> 32));
    wr32(c, reg_offset(win, REG_UB_LO), ((uint32_t)cpu & UBUS_REMAP_MASK) | 1);
    wr32(c, reg_offset(win, REG_UB_HI), (uint32_t)(cpu >> 32));
}

static uint32_t hw_size(int c, int win)
{
    return hw32(c, reg_offset(win, REG_RC_LO)) & RC_BAR_SIZE_MASK;
}

int main(void)
{
    uint8_t before[4096];
    uint64_t x;
    uint32_t off;
    unsigned int size;
    int win, reg, rc;

    /* the boot firmware left a 64 GB window at CPU 0 on pcie1 */
    memset(fakePage, 0, sizeof(fakePage));
    memcpy(&fakePage[1][0x402c - PCIE_GUARD_PAGE], "\x15\x00\x00\x00", 4);
    memcpy(&fakePage[1][0x4030 - PCIE_GUARD_PAGE], "\x10\x00\x00\x00", 4);
    memcpy(&fakePage[1][0x40ac - PCIE_GUARD_PAGE], "\x01\x00\x00\x00", 4);
    /* a controller missing from the tree may be unclocked: not read */
    missingNode = "/axi/pcie@1000110000";
    rc = rpi_pcie_guard_init(NULL);
    expect("missing node left alone", rc == 0 && hw_size(1, 0) != 0);
    expect("missing node hidden, not trapped", hidden[1] == 1 &&
        trapped[1] == 0 && hidden[2] == 0 && trapped[2] == 1);
    missingNode = "";
    memset(hidden, 0, sizeof(hidden));
    memset(trapped, 0, sizeof(trapped));
    disabledNode = "/axi/pcie@1000110000";
    rc = rpi_pcie_guard_init(NULL);
    expect("disabled controller left alone", rc == 0 && hw_size(1, 0) != 0);
    expect("disabled controller hidden, not trapped", hidden[1] == 1 &&
        trapped[1] == 0 && hidden[0] == 0 && trapped[0] == 1);
    disabledNode = "";
    memset(hidden, 0, sizeof(hidden));
    memset(trapped, 0, sizeof(trapped));
    rc = rpi_pcie_guard_init(NULL);
    expect("init disables the firmware window", rc == 1 && hw_size(1, 0) == 0);
    expect("enabled controllers trapped, not hidden", trapped[0] == 1 &&
        trapped[1] == 1 && trapped[2] == 1 && hidden[0] + hidden[1] +
        hidden[2] == 0);
    expect("init shadow matches", (rd32(1, 0x402c) & RC_BAR_SIZE_MASK) == 0);

    program(1, 0, 0x1001000000ULL, 9, 0x01000000);
    expect("16 MB at 16 MB accepted", hw_size(1, 0) == 9);
    expect("read back RC_LO", rd32(1, 0x402c) == 0x01000009);
    program(1, 1, 0x2000000000ULL, 9, 0);
    expect("window at CPU 0 refused", hw_size(1, 1) == 0);
    expect("refused window reads back", rd32(1, reg_offset(1, REG_RC_LO)) ==
        9 && rd32(1, reg_offset(1, REG_UB_LO)) == 1);
    program(1, 2, 0x2000000000ULL, 0x1c, 0x5ff000);
    expect("4 KB ending at the payload base refused", hw_size(1, 2) == 0);
    program(1, 2, 0x2000000000ULL, 0x1c, PAYLOAD_BASE);
    expect("4 KB at the payload base accepted", hw_size(1, 2) == 0x1c);
    for (rc = 22; rc < 0x1c; rc++) {
        program(1, 3, 0x2000000000ULL, (uint32_t)rc, 0x40000000);
        expect("invalid size encoding refused", hw_size(1, 3) == 0);
    }
    program(1, 3, 0x2000000000ULL, 0x15, 0xfffffffffffff000ULL);
    expect("wrapping window refused", hw_size(1, 3) == 0);
    program(1, 9, 0xfffffff000ULL, 0x1c, 0x1000131000ULL);
    expect("MIP page window (window 10) accepted", hw_size(1, 9) == 0x1c);
    program(1, 9, 0, 0, 0);
    expect("disabled window accepted", hw_size(1, 9) == 0);
    program(1, 4, 0x2000000000ULL, 1, 0x1000110000ULL);
    expect("window over the PCIe registers refused", hw_size(1, 4) == 0);
    program(1, 4, 0x2000000000ULL, 0x1c, 0x1000130000ULL);
    expect("another controller's MSI page refused", hw_size(1, 4) == 0);
    program(1, 4, 0x2000000000ULL, 0x1d, 0x1000131000ULL);
    expect("8 KB over the MSI page refused", hw_size(1, 4) == 0);
    program(1, 4, 0x2000000000ULL, 9, 0xff000000ULL);
    expect("window ending at 4 GB accepted", hw_size(1, 4) == 9);
    program(1, 4, 0x2000000000ULL, 9, 0xff800000ULL);
    expect("window past 4 GB refused", hw_size(1, 4) == 0);
    program(1, 4, 0x2000000000ULL, 7, 0x1f00000000ULL);
    expect("RP1 window on pcie1 refused", hw_size(1, 4) == 0);
    program(2, 4, 0x2000000000ULL, 7, 0x1f00000000ULL);
    expect("RP1 window on pcie2 accepted", hw_size(2, 4) == 7);
    program(2, 4, 0, 0, 0);

    /* Every access that touches a window register other than as a whole
     * aligned 32-bit access is refused and changes nothing. */
    program(2, 0, 0x1001000000ULL, 9, 0x01000000);
    for (win = 0; win < PCIE_WINDOWS; win++) {
        for (reg = 0; reg < REG_COUNT; reg++) {
            uint32_t r0 = reg_offset(win, reg);

            for (size = 1; size <= 8; size <<= 1) {
                for (off = (r0 & ~7U) - 8; off < r0 + 4; off++) {
                    if (off + size <= r0 || off >= r0 + 4 ||
                            (off == r0 && size == 4))
                        continue;
                    memcpy(before, fakePage[2], sizeof(before));
                    x = 0;
                    rc = access(2, off, size, 1, &x, 0, 1);
                    expect("partial or wide write refused", rc == 0);
                    expect("hardware unchanged",
                        memcmp(before, fakePage[2], sizeof(before)) == 0);
                    rc = access(2, off, size, 0, &x, 0, 1);
                    expect("partial or wide read refused", rc == 0);
                }
            }
        }
    }
    expect("window still as programmed", hw_size(2, 0) == 9 &&
        hw32(2, 0x40ac) == 0x01000001);

    /* other registers pass through */
    expect("MISC_CTRL write", wr32(2, 0x4008, 0x12345678) == 1 &&
        hw32(2, 0x4008) == 0x12345678);
    fakePage[2][0x400 + 0] = 0x80;
    x = 0;
    expect("byte read, sign extended", access(2, 0x4400, 1, 0, &x, 1, 1) == 1 &&
        x == 0xffffffffffffff80ULL);
    x = 0;
    expect("byte read, 32-bit register", access(2, 0x4400, 1, 0, &x, 1, 0) ==
        1 && x == 0xffffff80ULL);
    x = 0x1122334455667788ULL;
    expect("64-bit write elsewhere", access(2, 0x4500, 8, 1, &x, 0, 1) == 1);
    x = 0;
    expect("64-bit read elsewhere", access(2, 0x4500, 8, 0, &x, 0, 1) == 1 &&
        x == 0x1122334455667788ULL);
    x = 0;
    expect("misaligned access refused", access(2, 0x4501, 4, 0, &x, 0, 0) == 0);

    {
        struct el2_regs r;

        memset(&r, 0, sizeof(r));
        expect("no ISV refused", el2_mmio_emulate(&r, (2ULL << 22) | ESR_WNR,
            pcieBase[2] + 0x4008, pcie_mmio_trap) == 0);
        expect("other page refused", el2_mmio_emulate(&r, ESR_ISV |
            (2ULL << 22), pcieBase[2] + 0x3008, pcie_mmio_trap) == 0);
        /* a store of xzr (Rt 31) writes zero */
        expect("xzr store", el2_mmio_emulate(&r, ESR_ISV | (2ULL << 22) |
            (31ULL << 16) | ESR_WNR, pcieBase[2] + 0x4008,
            pcie_mmio_trap) == 1 && hw32(2, 0x4008) == 0);
    }

    printf("%s: %d failure%s\n", failures ? "FAIL" : "PASS", failures,
        failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
