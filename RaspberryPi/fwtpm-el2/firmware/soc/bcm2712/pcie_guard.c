/* pcie_guard.c
 *
 * Keeps PCIe bus masters out of the memory the monitor hides. A BCM2712 PCIe
 * root complex reaches system memory through up to ten inbound windows, each
 * an RC_BAR (PCIe base and power-of-two size) plus a UBUS remap (CPU base).
 * The page holding those registers is unmapped in stage 2, so the payload's
 * driver programs them through the monitor. A window is enabled only when its
 * CPU range lies between PAYLOAD_BASE and 4 GB (payload RAM, and any gaps in
 * /memory there), or is exactly the controller's MSI page, or for pcie2 lies
 * in RP1's peripheral window; any other target, such as BL31, the monitor or
 * the controllers' own registers, keeps it disabled. The payload reads back
 * the values it wrote. Everything else on the page passes through.
 *
 * This covers NVMe and every RP1 device (USB, Ethernet, SD), which all reach
 * memory through these windows. The bus masters on the SoC itself are
 * dev_guard.c's. A controller reset returns every window to disabled.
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
#include "fdt.h"
#include "pcie_guard.h"
#include "uart.h"

#define PCIE_NUM            3
#define PCIE_WINDOWS        10
#define PCIE_GUARD_PAGE     0x4000U
#define PCIE_BLOCK_SIZE     0x10000U
#define RC_BAR_SIZE_MASK    0x1fU
#define UBUS_REMAP_MASK     0xfffff000U

enum { REG_RC_LO = 0, REG_RC_HI, REG_UB_LO, REG_UB_HI, REG_COUNT };

static const uint64_t pcieBase[PCIE_NUM] = {
    0x1000100000ULL, 0x1000110000ULL, 0x1000120000ULL
};
/* MSI target page of each controller (pcie0: none known, so none allowed) */
static const uint64_t pcieMip[PCIE_NUM] = {
    0, 0x1000131000ULL, 0x1000130000ULL
};
#define RP1_PERIPH_BASE     0x1f00000000ULL
#define RP1_PERIPH_SIZE     0x00400000ULL
#define RAM_LIMIT           (1ULL << 32)

static const char *const pcieNode[PCIE_NUM] = {
    "/axi/pcie@1000100000", "/axi/pcie@1000110000", "/axi/pcie@1000120000"
};

/* The values the payload wrote; the hardware holds them only when safe. */
static uint32_t pcieShadow[PCIE_NUM][PCIE_WINDOWS][REG_COUNT];
static volatile char pcieLock;
static unsigned int pcieRefused;

static uint32_t reg_offset(int win, int reg)
{
    uint32_t rc = (win < 3) ? 0x402c + 8 * win : 0x40d4 + 8 * (win - 3);
    uint32_t ub = (win < 3) ? 0x40ac + 8 * win : 0x410c + 8 * (win - 3);

    switch (reg) {
        case REG_RC_LO: return rc;
        case REG_RC_HI: return rc + 4;
        case REG_UB_LO: return ub;
        default:        return ub + 4;
    }
}

static inline uint32_t mmio_rd32(uint64_t a)
{
    return (uint32_t)el2_mmio_pass(a, 4, 0, 0);
}

static inline void mmio_wr32(uint64_t a, uint32_t v)
{
    (void)el2_mmio_pass(a, 4, 1, v);
}

/* Window size from the RC_BAR encoding: 0x1c-0x1f are 4-32 KB, 1-21 are
 * 64 KB-64 GB, 0 is disabled, anything else is not a valid size. */
static uint64_t win_size(uint32_t enc)
{
    if (enc >= 0x1c)
        return 4096ULL << (enc - 0x1c);
    if (enc >= 1 && enc <= 21)
        return 1ULL << (enc + 15);
    return 0;
}

static int win_safe(int c, const uint32_t *w)
{
    uint32_t enc = w[REG_RC_LO] & RC_BAR_SIZE_MASK;
    uint64_t size, cpu, end;

    if (enc == 0)
        return 1;
    size = win_size(enc);
    cpu = ((uint64_t)w[REG_UB_HI] << 32) | (w[REG_UB_LO] & UBUS_REMAP_MASK);
    end = cpu + size;
    if (size == 0 || end < cpu)
        return 0;
    if (cpu >= PAYLOAD_BASE && end <= RAM_LIMIT)
        return 1;
    if (pcieMip[c] != 0 && cpu == pcieMip[c] && size == 0x1000)
        return 1;
    if (c == 2 && cpu >= RP1_PERIPH_BASE &&
            end <= RP1_PERIPH_BASE + RP1_PERIPH_SIZE)
        return 1;
    return 0;
}

/* Load the shadow of one window into the hardware, enabled only when safe.
 * The size goes in last, so no half-written window is ever live. */
static int win_apply(int c, int win)
{
    const uint32_t *w = pcieShadow[c][win];
    uint64_t b = pcieBase[c];
    int safe = win_safe(c, w);

    mmio_wr32(b + reg_offset(win, REG_RC_LO), w[REG_RC_LO] & ~RC_BAR_SIZE_MASK);
    mmio_wr32(b + reg_offset(win, REG_RC_HI), w[REG_RC_HI]);
    mmio_wr32(b + reg_offset(win, REG_UB_LO), w[REG_UB_LO]);
    mmio_wr32(b + reg_offset(win, REG_UB_HI), w[REG_UB_HI]);
    if (safe)
        mmio_wr32(b + reg_offset(win, REG_RC_LO), w[REG_RC_LO]);
    return safe;
}

static void report_refused(int c, int win)
{
    const uint32_t *w = pcieShadow[c][win];

    if (__atomic_fetch_add(&pcieRefused, 1, __ATOMIC_RELAXED) >= 8)
        return;
    uart_lock();
    uart_puts("el2: pcie");
    uart_dec((uint64_t)c);
    uart_puts(" inbound window ");
    uart_dec((uint64_t)win + 1);
    uart_puts(" to CPU ");
    uart_hex(((uint64_t)w[REG_UB_HI] << 32) | (w[REG_UB_LO] & UBUS_REMAP_MASK));
    uart_puts(" is not allowed: kept disabled\n");
    uart_unlock();
}

/* Find the window register an access of size bytes at off touches. Returns 1
 * with *win and *reg set when it is exactly one whole register, -1 when it
 * touches one in any other way, 0 when it touches none. */
static int find_window(uint32_t off, uint32_t size, int *win, int *reg)
{
    uint32_t r;
    int i, j;

    for (i = 0; i < PCIE_WINDOWS; i++) {
        for (j = 0; j < REG_COUNT; j++) {
            r = reg_offset(i, j);
            if (off + size <= r || off >= r + 4)
                continue;
            if (off != r || size != 4)
                return -1;
            *win = i;
            *reg = j;
            return 1;
        }
    }
    return 0;
}

static int pcie_mmio_trap(uint64_t ipa, unsigned int size, int write,
    uint64_t *val)
{
    uint32_t off;
    int c, win, reg, hit;

    for (c = 0; c < PCIE_NUM; c++) {
        if ((ipa & ~0xfffULL) == pcieBase[c] + PCIE_GUARD_PAGE)
            break;
    }
    if (c == PCIE_NUM)
        return 0;
    off = PCIE_GUARD_PAGE + (uint32_t)(ipa & 0xfff);
    hit = find_window(off, size, &win, &reg);
    /* only a whole aligned 32-bit access reaches a window register */
    if (hit < 0)
        return 0;
    if (hit == 0) {
        *val = el2_mmio_pass(ipa, size, write, *val);
        return 1;
    }
    while (__atomic_test_and_set(&pcieLock, __ATOMIC_ACQUIRE))
        ;
    if (write) {
        pcieShadow[c][win][reg] = (uint32_t)*val;
        /* Linux writes the remap high word last; before that the window
         * is half written and its refusal is expected. */
        if (!win_apply(c, win) && reg == REG_UB_HI)
            report_refused(c, win);
    }
    else {
        *val = pcieShadow[c][win][reg];
    }
    __atomic_clear(&pcieLock, __ATOMIC_RELEASE);
    return 1;
}

int rpi_pcie_guard_init(void *fdt)
{
    const uint8_t *status;
    uint32_t len = 0;
    int c, win, reg, enabled, disabled = 0;

    for (c = 0; c < PCIE_NUM; c++) {
        /* A disabled or unknown controller may be unclocked, so its
         * registers are not read, and it may still hold a window the boot
         * firmware set up: its whole register block is hidden. */
        if (fdt_find_prop_path(fdt, pcieNode[c], "reg", &len) == NULL) {
            uart_lock();
            uart_puts("el2: ");
            uart_puts(pcieNode[c]);
            uart_puts(" not in the device tree, hidden\n");
            uart_unlock();
            enabled = 0;
        }
        else {
            status = fdt_find_prop_path(fdt, pcieNode[c], "status", &len);
            enabled = status == NULL || (len >= 2 && status[0] == 'o' &&
                status[1] == 'k');
        }
        if (!enabled) {
            if (el2_stage2_hide(pcieBase[c], PCIE_BLOCK_SIZE) != 0)
                return -1;
            continue;
        }
        if (el2_stage2_trap(pcieBase[c] + PCIE_GUARD_PAGE,
                pcie_mmio_trap) != 0)
            return -1;
        /* What the boot firmware left behind, for example a window over all
         * of memory for booting from NVMe. */
        for (win = 0; win < PCIE_WINDOWS; win++) {
            for (reg = 0; reg < REG_COUNT; reg++)
                pcieShadow[c][win][reg] = mmio_rd32(pcieBase[c] +
                    reg_offset(win, reg));
            if (!win_apply(c, win)) {
                pcieShadow[c][win][REG_RC_LO] &= ~RC_BAR_SIZE_MASK;
                disabled++;
            }
        }
    }
    return disabled;
}
