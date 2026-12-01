/* test_smc.c
 *
 * Host test of the BCM2712 (CM5) SMC filter: suspend calls refused and
 * hidden from PSCI_FEATURES, CPU_ON checked, recorded and redirected to the
 * monitor's entry before it reaches BL31, the record released when BL31
 * refuses, and everything else forwarded unchanged.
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

#include "smp.c"

static int failures;
static int forwards;
static struct el2_regs seen;    /* what BL31 got */
static uint64_t bl31Rc;
static int pending[PLAT_MAX_CPUS];
static uint64_t bootEntry[PLAT_MAX_CPUS], bootCtx[PLAT_MAX_CPUS];
static int releases;

void el2_secondary_entry(void)
{
}

void el2_smc_forward(struct el2_regs *r)
{
    forwards++;
    seen = *r;
    r->x[0] = bl31Rc;
}

int el2_cpu_boot_claim(unsigned int cpu, uint64_t entry, uint64_t ctx)
{
    if (cpu >= PLAT_MAX_CPUS || pending[cpu])
        return -1;
    pending[cpu] = 1;
    bootEntry[cpu] = entry;
    bootCtx[cpu] = ctx;
    return 0;
}

void el2_cpu_boot_release(unsigned int cpu)
{
    pending[cpu] = 0;
    releases++;
}

#define CHECK(cond, what) do { \
    if (!(cond)) { \
        printf("FAIL: %s\n", what); \
        failures++; \
    } \
} while (0)

static struct el2_regs r;

static void smc(uint64_t fid, uint64_t a1, uint64_t a2, uint64_t a3)
{
    memset(&r, 0, sizeof(r));
    memset(&seen, 0, sizeof(seen));
    r.x[0] = fid;
    r.x[1] = a1;
    r.x[2] = a2;
    r.x[3] = a3;
    soc_handle_smc(&r);
}

static void test_suspend(void)
{
    static const uint32_t ids[] = {
        PSCI_CPU_SUSPEND_32, PSCI_CPU_SUSPEND_64, PSCI_CPU_DEFAULT_SUSPEND_32,
        PSCI_CPU_DEFAULT_SUSPEND_64, PSCI_SYSTEM_SUSPEND_32,
        PSCI_SYSTEM_SUSPEND_64
    };
    unsigned int i;

    for (i = 0; i < sizeof(ids) / sizeof(ids[0]); i++) {
        smc(ids[i], 0, 0, 0);
        CHECK(r.x[0] == PSCI_NOT_SUPPORTED, "suspend refused");
        smc(PSCI_FEATURES, ids[i], 0, 0);
        CHECK(r.x[0] == PSCI_NOT_SUPPORTED, "suspend hidden from FEATURES");
    }
    CHECK(forwards == 0, "no suspend call reached BL31");
    bl31Rc = 0;
    smc(PSCI_FEATURES, PSCI_CPU_ON_64, 0, 0);
    CHECK(forwards == 1 && r.x[0] == 0, "FEATURES(CPU_ON) forwarded");
}

static void test_cpu_on(void)
{
    int f = forwards;

    /* Aff1 is the core on the A76; Aff0 set, core 4, Aff2, Aff3 refused */
    smc(PSCI_CPU_ON_64, 0x1, 0x1000, 0);
    CHECK(r.x[0] == PSCI_INVALID_PARAMETERS, "Aff0 refused");
    smc(PSCI_CPU_ON_64, 0x400, 0x1000, 0);
    CHECK(r.x[0] == PSCI_INVALID_PARAMETERS, "core 4 refused");
    smc(PSCI_CPU_ON_64, 0x10100, 0x1000, 0);
    CHECK(r.x[0] == PSCI_INVALID_PARAMETERS, "Aff2 refused");
    smc(PSCI_CPU_ON_64, 0x100000100ULL, 0x1000, 0);
    CHECK(r.x[0] == PSCI_INVALID_PARAMETERS, "Aff3 refused");
    CHECK(forwards == f, "no refused CPU_ON reached BL31");

    bl31Rc = 0;
    smc(PSCI_CPU_ON_64, 0x100, 0x1000, 0x77);
    CHECK(r.x[0] == 0 && forwards == f + 1, "cpu1 on");
    CHECK(seen.x[1] == 0x100 &&
        seen.x[2] == (uint64_t)(uintptr_t)el2_secondary_entry &&
        seen.x[3] == 0, "BL31 starts the core in the monitor");
    CHECK(pending[1] && bootEntry[1] == 0x1000 && bootCtx[1] == 0x77,
        "payload entry kept for the monitor");

    /* the core has not taken its record yet */
    smc(PSCI_CPU_ON_32, 0x100, 0x2000, 0);
    CHECK(r.x[0] == PSCI_ON_PENDING && forwards == f + 1, "on pending");
    CHECK(bootEntry[1] == 0x1000, "record unchanged");

    /* BL31 refuses: the record is released, its status passed back */
    bl31Rc = (uint64_t)-4;
    smc(PSCI_CPU_ON_64, 0x200, 0x3000, 0);
    CHECK(r.x[0] == (uint64_t)-4 && releases == 1 && !pending[2],
        "BL31 refusal releases the record");
    bl31Rc = 0;
    smc(PSCI_CPU_ON_64, 0x200, 0x3000, 0);
    CHECK(r.x[0] == 0 && pending[2], "cpu2 on after the refusal");
}

static void test_forward(void)
{
    int f = forwards;

    bl31Rc = 0x10002;
    smc(0x84000000U, 0, 0, 0);
    CHECK(forwards == f + 1 && r.x[0] == 0x10002, "PSCI_VERSION forwarded");
    bl31Rc = 0;
    smc(0x84000009U, 0x11, 0x22, 0x33);
    CHECK(seen.x[0] == 0x84000009U && seen.x[1] == 0x11 && seen.x[2] == 0x22 &&
        seen.x[3] == 0x33, "SYSTEM_RESET forwarded unchanged");
    smc(0xC2000001U, 0x44, 0, 0);
    CHECK(seen.x[0] == 0xC2000001U && seen.x[1] == 0x44, "SiP call forwarded");
    CHECK(soc_handle_hvc(&r) == 0, "HVC left to the fwTPM");
}

int main(void)
{
    test_suspend();
    test_cpu_on();
    test_forward();
    if (failures != 0) {
        printf("test_smc: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_smc: PASS\n");
    return 0;
}
