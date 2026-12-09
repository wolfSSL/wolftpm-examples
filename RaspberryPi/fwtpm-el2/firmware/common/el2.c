/* el2.c
 *
 * EL2 monitor core for the Raspberry Pi SoCs. The payload (Linux) runs at EL1
 * behind an identity stage-2 map that leaves out the monitor's own memory.
 * Devices are passed through and interrupts are not virtualised: the GIC, the
 * timers and every peripheral belong to the payload. SMCs are trapped and
 * handed to the SoC code (soc/<soc>/smp.c), which makes every core enter EL1
 * through the monitor.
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

#include "platform.h"
#include "el2.h"
#include "fdt.h"
#include "ramrange.h"
#include "uart.h"

#define SYSREG_READ(reg, v)  __asm__ volatile("mrs %0, " #reg : "=r"(v))
#define SYSREG_WRITE(reg, v) __asm__ volatile("msr " #reg ", %0" \
                                 :: "r"((uint64_t)(v)))
#define ISB()                __asm__ volatile("isb")
#define DSB()                __asm__ volatile("dsb sy")

/* EL2 stage-1, 39-bit VA, 1 GB blocks. */
/* AP[1] is RES1 in the EL2 regime, which has no EL0 */
#define S1_BLOCK_NORMAL     0x0000000000000741ULL /* AttrIdx0, AF, inner sh */
#define S1_BLOCK_DEVICE     (0x0000000000000445ULL | (1ULL << 54)) /* XN */
#define S1_TABLE            0x0000000000000003ULL
#define S1_RAM_BLOCKS       4
#define MAIR_EL2_VALUE      0x00000000000004FFULL /* 0: Normal WB, 1: Device */
#define TCR_EL2_VALUE       0x0000000080823519ULL /* T0SZ=25, 4K, PS=40-bit */

/* Stage-2, 40-bit IPA, starting at level 1 with two concatenated tables.
 * MemAttr=1111 and S2AP=11 make stage-2 transparent: the payload's own
 * stage-1 attributes and permissions decide. */
#define S2_BLOCK            0x00000000000007FDULL
#define S2_PAGE             0x00000000000007FFULL
#define S2_TABLE            0x0000000000000003ULL
#define S2_L1_ENTRIES       1024
#define VTCR_EL2_VALUE      0x0000000080023558ULL /* T0SZ=24 SL0=1 PS=40-bit */

#define HCR_VM              (1ULL << 0)
#define HCR_SWIO            (1ULL << 1)  /* EL1 DC ISW cleans as well */
#define HCR_IMO             (1ULL << 4)
#define HCR_TSC             (1ULL << 19)
#define HCR_RW              (1ULL << 31)
#define HCR_APK             (1ULL << 40)
#define HCR_API             (1ULL << 41)

#define SCTLR_EL1_RES1      0x30d00800ULL
#define SCTLR_M             (1ULL << 0)
#define SCTLR_C             (1ULL << 2)
#define SCTLR_I             (1ULL << 12)
#define SCTLR_EL1_SPAN      (1ULL << 23)
#define SCTLR_EL1_DSSBS     (1ULL << 44)

#define SPSR_EL1H_MASKED    0x3c5ULL
#define SPSR_MODE_MASK      0xfULL
#define SPSR_AARCH32        (1ULL << 4)
#define SPSR_MODE_EL0T      0x0ULL
#define SPSR_MODE_EL1H      0x5ULL
#define SPSR_SSBS           (1ULL << 12)
#define SPSR_PAN            (1ULL << 22)

#define ESR_EC(esr)         (((esr) >> 26) & 0x3f)
#define ESR_IL              (1ULL << 25)
#define ESR_EC_HVC64        0x16
#define ESR_EC_SMC64        0x17
#define ESR_EC_IABT_LOW     0x20
#define ESR_EC_IABT_CUR     0x21
#define ESR_EC_DABT_LOW     0x24
#define ESR_EC_DABT_CUR     0x25
#define ESR_FSC_EXTABT      0x10

#define BOOT_FREE                   0U
#define BOOT_CLAIMED                1U  /* record being written */
#define BOOT_PENDING                2U  /* record complete, core may read it */

#define S2_FAULT_LOG_MAX    8

struct el2_cpu_boot {
    uint64_t entry;
    uint64_t ctx;
    uint32_t state;     /* BOOT_*: one CPU_ON owns it until the core reads it */
};

static uint64_t el2S1L1[512] __attribute__((aligned(4096)));
#ifdef PLAT_IO_BASE
/* the gigabyte that holds RAM below PLAT_IO_BASE and devices above it */
static uint64_t el2S1L2Io[512] __attribute__((aligned(4096)));
#endif
static uint64_t el2S2L1[S2_L1_ENTRIES] __attribute__((aligned(8192)));
static uint64_t el2S2L2[512] __attribute__((aligned(4096)));
static uint64_t el2S2L3[512] __attribute__((aligned(4096)));
/* The two device blocks (AXI and SoC) split into 2 MB blocks, and a few of
 * those into pages, for the pages the payload may not reach directly. */
#define S2_IO_L3_TABLES     12
static uint64_t el2S2L2Io[2][512] __attribute__((aligned(4096)));
static uint64_t el2S2L3Io[S2_IO_L3_TABLES][512] __attribute__((aligned(4096)));
static int el2S2L3IoUsed;
#define EL2_TRAPS           4
static struct {
    uint64_t page;
    el2_trap_fn fn;
} el2Traps[EL2_TRAPS];
static int el2TrapCount;
static struct el2_cpu_boot el2CpuBoot[PLAT_MAX_CPUS];
#define EL2_RAM_RANGES      8
static struct fdt_range el2Ram[EL2_RAM_RANGES];
static int el2RamCount;
static unsigned int el2S2Faults;

int el2_cpu_id(void)
{
    uint64_t mpidr;

    SYSREG_READ(mpidr_el1, mpidr);
    return (int)((mpidr >> PLAT_MPIDR_CPU_SHIFT) & 0xff);
}

int el2_guest_range_ok(uint64_t ipa, uint64_t len)
{
    return ram_range_ok(el2Ram, el2RamCount, ipa, len);
}

void el2_ram_init(void *fdt)
{
    struct fdt_range r[EL2_RAM_RANGES];
    uint64_t lim = RAM_RANGE_LIMIT, blk, end;
    int n, i, used;

    n = fdt_memory_ranges(fdt, r, EL2_RAM_RANGES);
    for (i = 0; i < n; i++) {
        end = r[i].base + r[i].size;
        if (end < r[i].base || r[i].base >= lim)
            continue;
        el2Ram[el2RamCount].base = r[i].base;
        el2Ram[el2RamCount].size = (end > lim ? lim : end) - r[i].base;
        el2RamCount++;
    }
    if (el2RamCount == 0) {
        uart_puts("el2: no RAM below 4 GB in the device tree\n");
        uart_puts("el2: payload not started\n");
        for (;;)
            __asm__ volatile("wfi");
    }
    /* The monitor maps only gigabytes that hold RAM. */
    for (blk = 0; blk < S1_RAM_BLOCKS; blk++) {
        used = 0;
        for (i = 0; i < el2RamCount; i++) {
            if (el2Ram[i].base < ((blk + 1) << 30) &&
                    el2Ram[i].base + el2Ram[i].size > (blk << 30))
                used = 1;
        }
        if (!used && blk != PLAT_IO_GB0)
            el2S1L1[blk] = 0;
    }
#ifdef PLAT_IO_BASE
    /* and in the gigabyte shared with the devices, only 2 MB blocks of RAM */
    for (blk = 0; blk < 512; blk++) {
        uint64_t pa = ((uint64_t)PLAT_IO_GB0 << 30) + (blk << 21);

        if (pa >= PLAT_IO_BASE)
            break;
        used = 0;
        for (i = 0; i < el2RamCount; i++) {
            if (el2Ram[i].base < pa + (1ULL << 21) &&
                    el2Ram[i].base + el2Ram[i].size > pa)
                used = 1;
        }
        if (!used)
            el2S1L2Io[blk] = 0;
    }
#endif
    DSB();
    __asm__ volatile("tlbi alle2");
    DSB();
    ISB();
}

void el2_require_reserved(void *fdt)
{
    int rc = fdt_reserved_covers(fdt, MONITOR_BASE, MONITOR_SIZE);

    if (rc == 0)
        return;
    uart_puts(rc == FDT_E_BAD ? "el2: no usable device tree\n" :
        "el2: device tree does not reserve the monitor (overlay missing?)\n");
    uart_puts("el2: payload not started\n");
    for (;;)
        __asm__ volatile("wfi");
}

static void el2_s2_replace(uint64_t *entry, uint64_t value)
{
    /* break before make: the old entry may be in a TLB */
    *entry = 0;
    DSB();
    __asm__ volatile("tlbi vmalls12e1");
    DSB();
    *entry = value;
}

int el2_stage2_trap_page(uint64_t ipa)
{
    uint64_t gb, blk, *l2, *l3, i;
    unsigned int idx = (unsigned int)(ipa >> 30);

#ifdef PLAT_IO_GB1
    if (idx != PLAT_IO_GB0 && idx != PLAT_IO_GB1)
        return -1;
#else
    if (idx != PLAT_IO_GB0)
        return -1;
#endif
    gb = (uint64_t)idx << 30;
    l2 = el2S2L2Io[idx == PLAT_IO_GB0 ? 0 : 1];
    if ((el2S2L1[idx] & S2_TABLE) != S2_TABLE) {
        for (i = 0; i < 512; i++)
            l2[i] = (gb + (i << 21)) | S2_BLOCK;
        el2_s2_replace(&el2S2L1[idx], (uint64_t)(uintptr_t)l2 | S2_TABLE);
    }
    blk = (ipa >> 21) & 0x1ff;
    if ((l2[blk] & S2_TABLE) != S2_TABLE) {
        if (el2S2L3IoUsed == S2_IO_L3_TABLES)
            return -1;
        l3 = el2S2L3Io[el2S2L3IoUsed++];
        for (i = 0; i < 512; i++)
            l3[i] = (gb + (blk << 21) + (i << 12)) | S2_PAGE;
        el2_s2_replace(&l2[blk], (uint64_t)(uintptr_t)l3 | S2_TABLE);
    }
    l3 = (uint64_t *)(uintptr_t)(l2[blk] & 0x0000fffffffff000ULL);
    l3[(ipa >> 12) & 0x1ff] = 0;
    DSB();
    __asm__ volatile("tlbi vmalls12e1");
    DSB();
    ISB();
    return 0;
}

int el2_stage2_hide(uint64_t ipa, uint64_t len)
{
    uint64_t pa;

    for (pa = ipa & ~0xfffULL; pa < ipa + len; pa += 0x1000) {
        if (el2_stage2_trap_page(pa) != 0)
            return -1;
    }
    return 0;
}

int el2_stage2_trap(uint64_t ipa, el2_trap_fn fn)
{
    if (el2TrapCount == EL2_TRAPS || el2_stage2_trap_page(ipa) != 0)
        return -1;
    el2Traps[el2TrapCount].page = ipa & ~0xfffULL;
    el2Traps[el2TrapCount].fn = fn;
    el2TrapCount++;
    return 0;
}

static int el2_mmio_trap(struct el2_regs *r, uint64_t esr, uint64_t ipa)
{
    int i;

    for (i = 0; i < el2TrapCount; i++) {
        if (el2Traps[i].page == (ipa & ~0xfffULL))
            return el2_mmio_emulate(r, esr, ipa, el2Traps[i].fn);
    }
    return 0;
}

void el2_dcache_clean(const void *addr, uint64_t len, int inval)
{
    uint64_t ctr, line, p, end;

    SYSREG_READ(ctr_el0, ctr);
    line = 4ULL << ((ctr >> 16) & 0xf);
    p = (uint64_t)(uintptr_t)addr & ~(line - 1);
    end = (uint64_t)(uintptr_t)addr + len;
    DSB();
    for (; p < end; p += line) {
        if (inval)
            __asm__ volatile("dc civac, %0" :: "r"(p) : "memory");
        else
            __asm__ volatile("dc cvac, %0" :: "r"(p) : "memory");
    }
    DSB();
}

void el2_irq_to_el2(int on)
{
    uint64_t hcr;

    SYSREG_READ(hcr_el2, hcr);
    hcr = on ? (hcr | HCR_IMO) : (hcr & ~HCR_IMO);
    SYSREG_WRITE(hcr_el2, hcr);
    ISB();
}

void el2_return_state_get(uint64_t *elr, uint64_t *spsr)
{
    SYSREG_READ(elr_el2, *elr);
    SYSREG_READ(spsr_el2, *spsr);
}

void el2_return_state_set(uint64_t elr, uint64_t spsr)
{
    SYSREG_WRITE(elr_el2, elr);
    SYSREG_WRITE(spsr_el2, spsr);
}

void el2_tables_init(void)
{
    uint64_t i;

    for (i = 0; i < S1_RAM_BLOCKS; i++)
        el2S1L1[i] = (i << 30) | S1_BLOCK_NORMAL;
#ifdef PLAT_IO_BASE
    for (i = 0; i < 512; i++) {
        uint64_t pa = ((uint64_t)PLAT_IO_GB0 << 30) + (i << 21);

        el2S1L2Io[i] = pa | ((pa >= PLAT_IO_BASE) ? S1_BLOCK_DEVICE :
            S1_BLOCK_NORMAL);
    }
    el2S1L1[PLAT_IO_GB0] = (uint64_t)(uintptr_t)el2S1L2Io | S1_TABLE;
#else
    el2S1L1[PLAT_IO_GB0] = ((uint64_t)PLAT_IO_GB0 << 30) | S1_BLOCK_DEVICE;
#endif
#ifdef PLAT_IO_GB1
    el2S1L1[PLAT_IO_GB1] = ((uint64_t)PLAT_IO_GB1 << 30) | S1_BLOCK_DEVICE;
#endif

    for (i = 0; i < S2_L1_ENTRIES; i++)
        el2S2L1[i] = (i << 30) | S2_BLOCK;
    for (i = 0; i < 512; i++)
        el2S2L2[i] = (i << 21) | S2_BLOCK;
#ifndef EL2_MONITOR_VISIBLE
    for (i = MONITOR_BASE >> 21; i < (PAYLOAD_BASE >> 21); i++)
        el2S2L2[i] = 0;
    /* The built-in BL31 is ordinary RAM as well. Left mapped, the payload
     * could patch it and take EL3, above the monitor. */
    for (i = PLAT_FW_SIZE >> 12; i < 512; i++)
        el2S2L3[i] = (i << 12) | S2_PAGE;
    el2S2L2[0] = (uint64_t)(uintptr_t)el2S2L3 | S2_TABLE;
#endif
    el2S2L1[0] = (uint64_t)(uintptr_t)el2S2L2 | S2_TABLE;
}

/* Drop stale cache lines over the monitor's memory, which it wrote with the
 * MMU off, by address: a set/way invalidate would also discard dirty lines
 * of BL31 and the shared L3. Boot core only, before its caches are enabled. */
static void el2_dcache_invalidate_monitor(void)
{
    uint64_t ctr, line, p;

    SYSREG_READ(ctr_el0, ctr);
    line = 4ULL << ((ctr >> 16) & 0xf);
    DSB();
    for (p = MONITOR_BASE; p < PAYLOAD_BASE; p += line)
        __asm__ volatile("dc ivac, %0" :: "r"(p) : "memory");
    DSB();
    ISB();
}

void el2_cpu_init(int bootCpu)
{
    uint64_t v, hcr;

    SYSREG_WRITE(mair_el2, MAIR_EL2_VALUE);
    SYSREG_WRITE(ttbr0_el2, (uintptr_t)el2S1L1);
    SYSREG_WRITE(tcr_el2, TCR_EL2_VALUE);
    ISB();
    __asm__ volatile("tlbi alle2");
    DSB();
    if (bootCpu)
        el2_dcache_invalidate_monitor();
    __asm__ volatile("ic iallu");
    DSB();
    ISB();
    SYSREG_READ(sctlr_el2, v);
    v |= SCTLR_M | SCTLR_C | SCTLR_I;
    SYSREG_WRITE(sctlr_el2, v);
    ISB();

    SYSREG_WRITE(vtcr_el2, VTCR_EL2_VALUE);
    SYSREG_WRITE(vttbr_el2, (uintptr_t)el2S2L1);
    ISB();
    __asm__ volatile("tlbi vmalls12e1");
    DSB();

    /* EL1 gets the physical counter and timer, the real ID registers and
     * every performance counter. */
    SYSREG_READ(cnthctl_el2, v);
    SYSREG_WRITE(cnthctl_el2, v | 0x3);
    SYSREG_WRITE(cntvoff_el2, 0);
    SYSREG_READ(midr_el1, v);
    SYSREG_WRITE(vpidr_el2, v);
    SYSREG_READ(mpidr_el1, v);
    SYSREG_WRITE(vmpidr_el2, v);
    SYSREG_WRITE(hstr_el2, 0);
    SYSREG_READ(pmcr_el0, v);
    SYSREG_WRITE(mdcr_el2, (v >> 11) & 0x1f);
    SYSREG_WRITE(cpacr_el1, 3ULL << 20);
    SYSREG_WRITE(sctlr_el1, SCTLR_EL1_RES1);

    hcr = HCR_RW | HCR_TSC | HCR_VM | HCR_SWIO;
    SYSREG_READ(id_aa64isar1_el1, v);
    if ((v & 0xff000ff0ULL) != 0)
        hcr |= HCR_API | HCR_APK;
    SYSREG_WRITE(hcr_el2, hcr);
    ISB();
}

void el2_secondary_main(void)
{
    int cpu = el2_cpu_id();
    struct el2_cpu_boot boot;

    /* Nothing another core wrote may be read before the caches are on. */
    el2_cpu_init(0);
    /* A core the boot firmware released early waits here for its CPU_ON. */
    while (__atomic_load_n(&el2CpuBoot[cpu].state, __ATOMIC_ACQUIRE) !=
            BOOT_PENDING)
        __asm__ volatile("wfe");
    boot = el2CpuBoot[cpu];
    el2_cpu_boot_release((unsigned int)cpu);
    uart_lock();
    uart_puts("el2: cpu");
    uart_dec((uint64_t)cpu);
    uart_puts(" stage-2 on, EL1 entry ");
    uart_hex(boot.entry);
    uart_puts("\n");
    uart_unlock();
    el2_enter_el1(boot.entry, boot.ctx);
}

int el2_cpu_boot_claim(unsigned int cpu, uint64_t entry, uint64_t ctx)
{
    uint32_t state = BOOT_FREE;

    /* One CPU_ON per core at a time, so a losing concurrent call cannot
     * change the record the winner's core will read. */
    if (cpu >= PLAT_MAX_CPUS || !__atomic_compare_exchange_n(
            &el2CpuBoot[cpu].state, &state, BOOT_CLAIMED, 0, __ATOMIC_ACQUIRE,
            __ATOMIC_RELAXED))
        return -1;
    el2CpuBoot[cpu].entry = entry;
    el2CpuBoot[cpu].ctx = ctx;
    /* a core already waiting (CM4) must not see PENDING before the record */
    __atomic_store_n(&el2CpuBoot[cpu].state, BOOT_PENDING, __ATOMIC_RELEASE);
    DSB();
    return 0;
}

void el2_cpu_boot_release(unsigned int cpu)
{
    __atomic_store_n(&el2CpuBoot[cpu].state, BOOT_FREE, __ATOMIC_RELEASE);
}

/* The payload touched memory that stage-2 does not map. Report it to EL1 as
 * a synchronous external abort, as a bus error on real hardware would be. */
static void el2_stage2_abort(uint64_t esr)
{
    uint64_t spsr, far, hpfar, elr, vbar, sctlr, ec, pstate;
    int isInsn = (ESR_EC(esr) == ESR_EC_IABT_LOW);
    int lower;

    SYSREG_READ(spsr_el2, spsr);
    SYSREG_READ(far_el2, far);
    SYSREG_READ(hpfar_el2, hpfar);
    SYSREG_READ(elr_el2, elr);

    if (__atomic_load_n(&el2S2Faults, __ATOMIC_RELAXED) < S2_FAULT_LOG_MAX &&
            __atomic_fetch_add(&el2S2Faults, 1, __ATOMIC_RELAXED) <
            S2_FAULT_LOG_MAX) {
        uart_lock();
        uart_puts("el2: stage-2 fault, IPA ");
        uart_hex(((hpfar & ~0xfULL) << 8) | (far & 0xfff));
        uart_puts(" pc ");
        uart_hex(elr);
        uart_puts(" from EL");
        uart_dec((spsr >> 2) & 0x3);
        uart_puts("\n");
        uart_unlock();
    }

    /* An AArch32 context can only be EL0 under an AArch64 EL1. */
    lower = (spsr & SPSR_AARCH32) != 0 ||
        (spsr & SPSR_MODE_MASK) == SPSR_MODE_EL0T;
    if (lower)
        ec = isInsn ? ESR_EC_IABT_LOW : ESR_EC_DABT_LOW;
    else
        ec = isInsn ? ESR_EC_IABT_CUR : ESR_EC_DABT_CUR;
    SYSREG_WRITE(esr_el1, (ec << 26) | (esr & ESR_IL) | ESR_FSC_EXTABT);
    SYSREG_WRITE(far_el1, far);
    SYSREG_WRITE(elr_el1, elr);
    SYSREG_WRITE(spsr_el1, spsr);

    SYSREG_READ(vbar_el1, vbar);
    if ((spsr & SPSR_AARCH32) != 0)
        vbar += 0x600;
    else if ((spsr & SPSR_MODE_MASK) == SPSR_MODE_EL0T)
        vbar += 0x400;
    else if ((spsr & SPSR_MODE_MASK) == SPSR_MODE_EL1H)
        vbar += 0x200;
    SYSREG_READ(sctlr_el1, sctlr);
    pstate = SPSR_EL1H_MASKED;
    /* PAN is set on exception entry unless SPAN is set; then it is kept */
    if ((sctlr & SCTLR_EL1_SPAN) == 0)
        pstate |= SPSR_PAN;
    else
        pstate |= spsr & SPSR_PAN;
    if ((sctlr & SCTLR_EL1_DSSBS) != 0)
        pstate |= SPSR_SSBS;
    SYSREG_WRITE(elr_el2, vbar);
    SYSREG_WRITE(spsr_el2, pstate);
}

void el2_lower_sync(struct el2_regs *r)
{
    uint64_t esr, elr, far, hpfar;

    SYSREG_READ(esr_el2, esr);
    switch (ESR_EC(esr)) {
        case ESR_EC_SMC64:
            soc_handle_smc(r);
            /* A trapped SMC reports its own address; step over it. */
            SYSREG_READ(elr_el2, elr);
            SYSREG_WRITE(elr_el2, elr + 4);
            break;
        case ESR_EC_HVC64:
            if (!soc_handle_hvc(r))
                el2_handle_hvc(r);
            break;
        case ESR_EC_DABT_LOW:
            SYSREG_READ(far_el2, far);
            SYSREG_READ(hpfar_el2, hpfar);
            if (el2_mmio_trap(r, esr, ((hpfar & ~0xfULL) << 8) |
                    (far & 0xfff))) {
                /* IL clear: a 16-bit T32 instruction (AArch32 EL0) */
                SYSREG_READ(elr_el2, elr);
                SYSREG_WRITE(elr_el2, elr + ((esr & ESR_IL) ? 4 : 2));
                break;
            }
            el2_stage2_abort(esr);
            break;
        case ESR_EC_IABT_LOW:
            el2_stage2_abort(esr);
            break;
        default:
            SYSREG_READ(elr_el2, elr);
            SYSREG_READ(far_el2, far);
            el2_panic(esr, elr, far, 8);
    }
}

void el2_panic(uint64_t esr, uint64_t elr, uint64_t far, uint64_t vec)
{
    uart_puts("\nel2: PANIC cpu");
    uart_dec((uint64_t)el2_cpu_id());
    uart_puts(" vector ");
    uart_dec(vec);
    uart_puts(" esr ");
    uart_hex(esr);
    uart_puts(" elr ");
    uart_hex(elr);
    uart_puts(" far ");
    uart_hex(far);
    uart_puts("\n");
    while (1)
        __asm__ volatile("wfi");
}
