/* smp.c (BCM2711)
 *
 * The BCM2711 boot stub (armstub8) has no EL3 runtime: SMC is undefined and
 * the other cores wait at EL2 on a spin table. The monitor releases them
 * into its own entry, where they wait for a CPU_ON, and offers PSCI 0.2 to
 * the payload by HVC; the overlay switches the cpus to enable-method psci.
 * SYSTEM_RESET and SYSTEM_OFF return, so Linux goes on to the watchdog,
 * which also carries the tryboot flag.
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
#include "psci.h"
#include "uart.h"

#define PSCI_VERSION                0x84000000U
#define PSCI_CPU_OFF                0x84000002U
#define PSCI_AFFINITY_INFO_32       0x84000004U
#define PSCI_AFFINITY_INFO_64       0xC4000004U
#define PSCI_MIGRATE_INFO_TYPE      0x84000006U
#define PSCI_ALREADY_ON             ((uint64_t)-4)
#define PSCI_MIGRATE_NONE           2
#define PSCI_AFF_ON                 0
#define PSCI_AFF_OFF                1

/* The host test replaces the barrier and event. */
#ifndef SMP_SEV
#define SMP_SEV()   __asm__ volatile("dsb sy; sev")
#endif

/* cores the payload has started (core 0 starts with it) */
static uint8_t cpuOn[PLAT_MAX_CPUS] = { 1 };

void soc_handle_smc(struct el2_regs *r)
{
    r->x[0] = PSCI_NOT_SUPPORTED;
}

static int target_cpu(uint64_t mpidr, unsigned int *cpu)
{
    *cpu = (unsigned int)((mpidr >> PLAT_MPIDR_CPU_SHIFT) & 0xff);
    return (mpidr & ~(0xffULL << PLAT_MPIDR_CPU_SHIFT)) == 0 &&
        *cpu < PLAT_MAX_CPUS;
}

int soc_handle_hvc(struct el2_regs *r)
{
    uint32_t fid = (uint32_t)r->x[0];
    unsigned int cpu;

    /* PSCI is SMCCC owner 4, standard secure service, IDs 0x00-0x1f */
    if ((fid & ~0x4000001fU) != 0x84000000U)
        return 0;
    switch (fid) {
        case PSCI_VERSION:
            r->x[0] = 2; /* 0.2 */
            break;
        case PSCI_CPU_ON_32:
        case PSCI_CPU_ON_64: {
            uint8_t off = 0;

            if (!target_cpu(r->x[1], &cpu))
                r->x[0] = PSCI_INVALID_PARAMETERS;
            /* one CPU_ON wins a core; a concurrent one sees it on */
            else if (!__atomic_compare_exchange_n(&cpuOn[cpu], &off, 1, 0,
                    __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
                r->x[0] = PSCI_ALREADY_ON;
            else if (el2_cpu_boot_claim(cpu, r->x[2], r->x[3]) != 0) {
                __atomic_store_n(&cpuOn[cpu], 0, __ATOMIC_RELEASE);
                r->x[0] = PSCI_ON_PENDING;
            }
            else {
                SMP_SEV();
                r->x[0] = 0;
            }
            break;
        }
        case PSCI_CPU_OFF:
            /* back to the monitor's entry, to wait for the next CPU_ON */
            __atomic_store_n(&cpuOn[el2_cpu_id()], 0, __ATOMIC_RELEASE);
            el2_secondary_entry();
            break;
        case PSCI_AFFINITY_INFO_32:
        case PSCI_AFFINITY_INFO_64:
            if (!target_cpu(r->x[1], &cpu) || r->x[2] != 0)
                r->x[0] = PSCI_INVALID_PARAMETERS;
            else
                r->x[0] = __atomic_load_n(&cpuOn[cpu], __ATOMIC_ACQUIRE) ?
                    PSCI_AFF_ON : PSCI_AFF_OFF;
            break;
        case PSCI_MIGRATE_INFO_TYPE:
            r->x[0] = PSCI_MIGRATE_NONE;
            break;
        default:
            r->x[0] = PSCI_NOT_SUPPORTED;
    }
    return 1;
}

static int prop_is(void *fdt, const char *path, const char *name,
    const char *want)
{
    const uint8_t *p;
    uint32_t len = 0, i;

    p = fdt_find_prop_path(fdt, path, name, &len);
    if (p == NULL)
        return 0;
    for (i = 0; want[i] != '\0'; i++) {
        if (i >= len || p[i] != (uint8_t)want[i])
            return 0;
    }
    return i < len && p[i] == '\0';
}

int soc_smp_init(void *fdt)
{
    static const char *const cpuPath[PLAT_MAX_CPUS] = {
        "/cpus/cpu@0", "/cpus/cpu@1", "/cpus/cpu@2", "/cpus/cpu@3"
    };
    volatile uint64_t *slot;
    unsigned int cpu;

    /* With spin-table left in place Linux would try to release the cores
     * through the hidden stub page and run on one core only. */
    if (!prop_is(fdt, "/psci", "method", "hvc")) {
        uart_puts("el2: device tree has no PSCI over HVC (overlay "
            "missing?)\n");
        return -1;
    }
    for (cpu = 0; cpu < PLAT_MAX_CPUS; cpu++) {
        if (!prop_is(fdt, cpuPath[cpu], "enable-method", "psci")) {
            uart_puts("el2: ");
            uart_puts(cpuPath[cpu]);
            uart_puts(" does not use PSCI (overlay missing?)\n");
            return -1;
        }
    }
    for (cpu = 1; cpu < PLAT_MAX_CPUS; cpu++) {
        slot = (volatile uint64_t *)(uintptr_t)(PLAT_SPIN_TABLE + 8 * cpu);
        if (*slot != 0) {
            uart_puts("el2: spin table already used, cores not started\n");
            return -1;
        }
        *slot = (uint64_t)(uintptr_t)el2_secondary_entry;
        /* the core polls with its caches off */
        el2_dcache_clean((const void *)slot, 8, 0);
    }
    SMP_SEV();
    return 0;
}
