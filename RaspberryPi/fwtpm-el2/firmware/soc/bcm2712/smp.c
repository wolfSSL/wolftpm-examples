/* smp.c (BCM2712)
 *
 * SMCs from the payload go to the built-in BL31, except that PSCI CPU_ON is
 * redirected so that every core enters EL1 through the monitor.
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
#include "psci.h"

void soc_handle_smc(struct el2_regs *r)
{
    uint32_t fid = (uint32_t)r->x[0];
    uint64_t cpu;

    /* A power-down suspend would resume at a payload address in EL2, so the
     * suspend calls are refused and hidden from PSCI_FEATURES. */
    if (psci_is_suspend(fid) || (fid == PSCI_FEATURES &&
            psci_is_suspend((uint32_t)r->x[1]))) {
        r->x[0] = PSCI_NOT_SUPPORTED;
        return;
    }
    if (fid == PSCI_CPU_ON_32 || fid == PSCI_CPU_ON_64) {
        cpu = (r->x[1] >> PLAT_MPIDR_CPU_SHIFT) & 0xff;
        if ((r->x[1] & ~(0xffULL << PLAT_MPIDR_CPU_SHIFT)) != 0 ||
                cpu >= PLAT_MAX_CPUS) {
            r->x[0] = PSCI_INVALID_PARAMETERS;
            return;
        }
        if (el2_cpu_boot_claim((unsigned int)cpu, r->x[2], r->x[3]) != 0) {
            r->x[0] = PSCI_ON_PENDING;
            return;
        }
        r->x[2] = (uint64_t)(uintptr_t)el2_secondary_entry;
        r->x[3] = 0;
        el2_smc_forward(r);
        if (r->x[0] != 0)
            el2_cpu_boot_release((unsigned int)cpu);
        return;
    }
    el2_smc_forward(r);
}

int soc_handle_hvc(struct el2_regs *r)
{
    (void)r;
    return 0;
}

int soc_smp_init(void *fdt)
{
    (void)fdt;
    return 0;
}
