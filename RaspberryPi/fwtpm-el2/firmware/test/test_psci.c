/* test_psci.c
 *
 * Host test of the BCM2711 (CM4) PSCI handler: function ID filtering,
 * MPIDR and affinity-level checks, CPU_ON against a core that is on or has
 * a start pending, CPU_OFF and AFFINITY_INFO, and the device tree checks
 * that refuse to release the cores without the overlay.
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

#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int sevCount;
#define SMP_SEV()   (sevCount++)

#include "smp.c"

static int failures;
static unsigned int curCpu;
static int bootPending[PLAT_MAX_CPUS];
static uint64_t bootEntry[PLAT_MAX_CPUS];
static jmp_buf offJmp;

/* stubs for what smp.c uses from the rest of the monitor */
int el2_cpu_id(void)
{
    return (int)curCpu;
}

int el2_cpu_boot_claim(unsigned int cpu, uint64_t entry, uint64_t ctx)
{
    (void)ctx;
    if (cpu >= PLAT_MAX_CPUS || bootPending[cpu])
        return -1;
    bootPending[cpu] = 1;
    bootEntry[cpu] = entry;
    return 0;
}

void el2_secondary_entry(void)
{
    longjmp(offJmp, 1);
}

void el2_dcache_clean(const void *p, uint64_t len, int poc)
{
    (void)p;
    (void)len;
    (void)poc;
}

void uart_puts(const char *s)
{
    (void)s;
}

static const char *dtPsciMethod;
static const char *dtCpuMethod[PLAT_MAX_CPUS];

uint8_t *fdt_find_prop_path(void *fdt, const char *path, const char *name,
    uint32_t *len)
{
    const char *v = NULL;

    (void)fdt;
    if (strcmp(path, "/psci") == 0 && strcmp(name, "method") == 0)
        v = dtPsciMethod;
    else if (strncmp(path, "/cpus/cpu@", 10) == 0 && path[11] == '\0' &&
            strcmp(name, "enable-method") == 0)
        v = dtCpuMethod[path[10] - '0'];
    if (v == NULL)
        return NULL;
    *len = (uint32_t)strlen(v) + 1;
    return (uint8_t *)(uintptr_t)v;
}

#define CHECK(cond, what) do { \
    if (!(cond)) { \
        printf("FAIL: %s\n", what); \
        failures++; \
    } \
} while (0)

static uint64_t call(uint64_t fid, uint64_t a1, uint64_t a2, uint64_t a3,
    int *handled)
{
    struct el2_regs r;

    memset(&r, 0, sizeof(r));
    r.x[0] = fid;
    r.x[1] = a1;
    r.x[2] = a2;
    r.x[3] = a3;
    *handled = soc_handle_hvc(&r);
    return r.x[0];
}

static uint64_t psci(uint64_t fid, uint64_t a1, uint64_t a2, uint64_t a3)
{
    int handled;
    uint64_t rc = call(fid, a1, a2, a3, &handled);

    CHECK(handled, "PSCI call not handled");
    return rc;
}

static void test_ids(void)
{
    int handled;

    CHECK(psci(PSCI_VERSION, 0, 0, 0) == 2, "version is 0.2");
    CHECK(psci(PSCI_MIGRATE_INFO_TYPE, 0, 0, 0) == PSCI_MIGRATE_NONE,
        "migrate info type");
    /* SYSTEM_RESET, SYSTEM_OFF and CPU_SUSPEND return to the caller */
    CHECK(psci(0x84000009U, 0, 0, 0) == PSCI_NOT_SUPPORTED, "system reset");
    CHECK(psci(0x84000008U, 0, 0, 0) == PSCI_NOT_SUPPORTED, "system off");
    CHECK(psci(0xC4000001U, 0, 0, 0) == PSCI_NOT_SUPPORTED, "cpu suspend");
    /* not PSCI: left to the fwTPM HVC handler */
    (void)call(0xC6000000U, 0, 0, 0, &handled);
    CHECK(!handled, "vendor HVC passed on");
    (void)call(0x84000020U, 0, 0, 0, &handled);
    CHECK(!handled, "ID above the PSCI range passed on");
    (void)call(0x85000000U, 0, 0, 0, &handled);
    CHECK(!handled, "other owner passed on");
}

static void test_cpu_on(void)
{
    /* core 0 is on from the start */
    CHECK(psci(PSCI_AFFINITY_INFO_64, 0, 0, 0) == PSCI_AFF_ON, "cpu0 on");
    CHECK(psci(PSCI_AFFINITY_INFO_64, 1, 0, 0) == PSCI_AFF_OFF, "cpu1 off");
    CHECK(psci(PSCI_CPU_ON_64, 0, 0x1000, 0) == PSCI_ALREADY_ON,
        "cpu0 already on");

    /* bad targets: Aff1 set, Aff2/Aff3 set, core 4, nonzero level */
    CHECK(psci(PSCI_CPU_ON_64, 0x100, 0x1000, 0) == PSCI_INVALID_PARAMETERS,
        "Aff1 refused");
    CHECK(psci(PSCI_CPU_ON_64, 0x10000, 0x1000, 0) ==
        PSCI_INVALID_PARAMETERS, "Aff2 refused");
    CHECK(psci(PSCI_CPU_ON_64, 0x100000000ULL, 0x1000, 0) ==
        PSCI_INVALID_PARAMETERS, "Aff3 refused");
    CHECK(psci(PSCI_CPU_ON_64, 4, 0x1000, 0) == PSCI_INVALID_PARAMETERS,
        "core 4 refused");
    CHECK(psci(PSCI_AFFINITY_INFO_64, 1, 1, 0) == PSCI_INVALID_PARAMETERS,
        "affinity level 1 refused");
    CHECK(sevCount == 0, "no event for a refused call");

    CHECK(psci(PSCI_CPU_ON_64, 1, 0x1000, 7) == 0, "cpu1 on");
    CHECK(bootPending[1] && bootEntry[1] == 0x1000, "cpu1 record");
    CHECK(sevCount == 1, "event sent");
    CHECK(psci(PSCI_AFFINITY_INFO_32, 1, 0, 0) == PSCI_AFF_ON, "cpu1 on");
    CHECK(psci(PSCI_CPU_ON_32, 1, 0x2000, 0) == PSCI_ALREADY_ON,
        "second CPU_ON already on");
    CHECK(bootEntry[1] == 0x1000, "record unchanged");

    /* cpu2's previous start not yet taken: on-pending, and still off */
    bootPending[2] = 1;
    CHECK(psci(PSCI_CPU_ON_64, 2, 0x3000, 0) == PSCI_ON_PENDING,
        "cpu2 on pending");
    CHECK(psci(PSCI_AFFINITY_INFO_64, 2, 0, 0) == PSCI_AFF_OFF,
        "cpu2 left off");
    bootPending[2] = 0;
    CHECK(psci(PSCI_CPU_ON_64, 2, 0x3000, 0) == 0, "cpu2 on after taken");
}

static void test_cpu_off(void)
{
    int handled;

    curCpu = 1;
    if (setjmp(offJmp) == 0) {
        (void)call(PSCI_CPU_OFF, 0, 0, 0, &handled);
        CHECK(0, "CPU_OFF returned");
    }
    curCpu = 0;
    CHECK(psci(PSCI_AFFINITY_INFO_64, 1, 0, 0) == PSCI_AFF_OFF, "cpu1 off");
    bootPending[1] = 0;
    CHECK(psci(PSCI_CPU_ON_64, 1, 0x4000, 0) == 0, "cpu1 on again");
    CHECK(bootEntry[1] == 0x4000, "new entry");
}

static void test_smp_init(void)
{
    unsigned int i;

    /* each refusal happens before the spin table is touched */
    dtPsciMethod = NULL;
    CHECK(soc_smp_init(NULL) == -1, "no /psci refused");
    dtPsciMethod = "smc";
    CHECK(soc_smp_init(NULL) == -1, "PSCI over SMC refused");
    dtPsciMethod = "hvcx";
    CHECK(soc_smp_init(NULL) == -1, "longer method refused");
    dtPsciMethod = "hvc";
    for (i = 0; i < PLAT_MAX_CPUS; i++)
        dtCpuMethod[i] = "psci";
    dtCpuMethod[3] = "spin-table";
    CHECK(soc_smp_init(NULL) == -1, "spin-table core refused");
    dtCpuMethod[3] = NULL;
    CHECK(soc_smp_init(NULL) == -1, "core without a method refused");
}

int main(void)
{
    test_ids();
    test_cpu_on();
    test_cpu_off();
    test_smp_init();
    if (failures != 0) {
        printf("test_psci: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_psci: PASS\n");
    return 0;
}
