/* test_hvc.c
 *
 * Host test of the fwTPM HVC entry: argument checks, the idle, running and
 * parked states, busy and resume, the NV export size reply, and that the
 * return state, FP/SIMD state and interrupt routing are put back after a
 * command. The monitor's job switch is replaced by a fake that either runs
 * the job to the end or parks it.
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

#define RPI_NV
#include "hvc.c"

#define GUEST_BASE      0x40000000ULL
#define GUEST_SIZE      0x100000ULL
#define ELR             0x1234000ULL
#define SPSR_UNMASKED   0x5ULL      /* EL1h, DAIF clear */
#define SPSR_MASKED     (0x5ULL | EL2_SPSR_I)

static int failures;

/* what the tests set */
static unsigned int curCpu;
static int parkNext;            /* the next start or resume parks */
static int cmdRc;
static unsigned int cmdRsp;
static int exportRc;
static unsigned int exportSz;
static uint64_t exportGen;
static uint64_t curSpsr;

/* what the stubs saw */
static int jobRuns, cmdCalls, exportCalls;
static void (*parkedFn)(void *);
static int irqOn, irqOnCount, fpDepth;
static uint64_t curElr, setElr, setSpsr;

unsigned int fwtpmNvFlags;
static uint64_t nvGeneration;
const uint32_t rpiNvExportMax = 0x20000;

uint64_t rpi_nv_generation(void)
{
    return nvGeneration;
}

int el2_cpu_id(void)
{
    return (int)curCpu;
}

int el2_guest_range_ok(uint64_t ipa, uint64_t len)
{
    return ipa >= GUEST_BASE && len <= GUEST_SIZE &&
        ipa - GUEST_BASE <= GUEST_SIZE - len;
}

void el2_irq_to_el2(int on)
{
    irqOn = on;
    if (on)
        irqOnCount++;
}

void el2_return_state_get(uint64_t *elr, uint64_t *spsr)
{
    *elr = curElr;
    *spsr = curSpsr;
}

void el2_return_state_set(uint64_t elr, uint64_t spsr)
{
    setElr = elr;
    setSpsr = spsr;
}

void el2_fp_save(void *state)
{
    (void)state;
    fpDepth++;
}

void el2_fp_restore(const void *state)
{
    (void)state;
    fpDepth--;
}

/* An interrupt taken at EL2 while the job runs overwrites ELR and SPSR. */
static int co_run(void (*fn)(void *))
{
    curElr = 0xdead0000;
    if (parkNext) {
        parkedFn = fn;
        return 1;
    }
    jobRuns++;
    fn((void *)0);
    parkedFn = NULL;
    return 0;
}

int el2_co_start(struct el2_co *co, void (*fn)(void *), void *arg,
    void *stackTop)
{
    (void)co;
    (void)arg;
    (void)stackTop;
    return co_run(fn);
}

int el2_co_resume(struct el2_co *co)
{
    (void)co;
    if (parkedFn == NULL) {
        printf("FAIL: resume with nothing parked\n");
        failures++;
        return 0;
    }
    return co_run(parkedFn);
}

int fwtpm_hvc_command(void *guestBuf, unsigned int cmdSz,
    unsigned int *rspSz)
{
    (void)guestBuf;
    (void)cmdSz;
    cmdCalls++;
    *rspSz = cmdRsp;
    return cmdRc;
}

int fwtpm_hvc_nv_export(void *guestBuf, unsigned int bufSz,
    unsigned int *imgSz, unsigned long long *gen)
{
    (void)guestBuf;
    (void)bufSz;
    exportCalls++;
    *imgSz = exportSz;
    *gen = exportGen;
    return exportRc;
}

#define CHECK(cond, what) do { \
    if (!(cond)) { \
        printf("FAIL: %s\n", what); \
        failures++; \
    } \
} while (0)

static struct el2_regs r;

static void hvc(uint64_t fid, uint64_t a1, uint64_t a2)
{
    memset(&r, 0, sizeof(r));
    r.x[0] = fid;
    r.x[1] = a1;
    r.x[2] = a2;
    r.x[3] = 0x5555;
    curElr = ELR;
    setElr = setSpsr = 0;
    el2_handle_hvc(&r);
}

static void test_info(void)
{
    hvc(FWTPM_HVC_INFO, 0, 0);
    CHECK(r.x[0] == 0 && r.x[1] == FWTPM_HVC_MAGIC &&
        r.x[2] == FWTPM_HVC_VERSION && r.x[3] == FWTPM_HVC_BUF_SIZE, "info");
    fwtpmNvFlags = 0;
    hvc(FWTPM_HVC_NV_INFO, 0, 0);
    CHECK(r.x[0] == 0 && r.x[1] == 0 && r.x[2] == 0, "volatile NV info");
    fwtpmNvFlags = FWTPM_HVC_NV_PERSISTENT;
    hvc(FWTPM_HVC_NV_INFO, 0, 0);
    CHECK(r.x[1] == FWTPM_HVC_NV_PERSISTENT && r.x[2] == rpiNvExportMax,
        "persistent NV info");
    hvc(0xC6005405U, 0, 0);
    CHECK(r.x[0] == (uint64_t)FWTPM_HVC_E_NOT_SUPPORTED, "unknown call");
}

static void test_command_args(void)
{
    int before = cmdCalls;

    nvGeneration = 9;
    hvc(FWTPM_HVC_COMMAND, GUEST_BASE + 0x800, 10);
    CHECK(r.x[0] == (uint64_t)FWTPM_HVC_E_INVALID, "unaligned buffer");
    CHECK(r.x[2] == 9 && r.x[3] == 0, "generation on a refusal");
    hvc(FWTPM_HVC_COMMAND, GUEST_BASE, FWTPM_HVC_BUF_SIZE + 1);
    CHECK(r.x[0] == (uint64_t)FWTPM_HVC_E_INVALID, "command too long");
    hvc(FWTPM_HVC_COMMAND, GUEST_BASE + GUEST_SIZE - 0x1000, 10);
    CHECK(r.x[0] == (uint64_t)FWTPM_HVC_E_INVALID, "buffer past RAM end");
    hvc(FWTPM_HVC_COMMAND, 0x200000, 10);
    CHECK(r.x[0] == (uint64_t)FWTPM_HVC_E_INVALID, "buffer in the monitor");
    curCpu = PLAT_MAX_CPUS;
    hvc(FWTPM_HVC_COMMAND, GUEST_BASE, 10);
    CHECK(r.x[0] == (uint64_t)FWTPM_HVC_E_INVALID, "core number too big");
    curCpu = 0;
    CHECK(cmdCalls == before, "no refused command ran");
}

static void test_command(void)
{
    curSpsr = SPSR_UNMASKED;
    cmdRc = 0;
    cmdRsp = 42;
    nvGeneration = 3;
    hvc(FWTPM_HVC_COMMAND, GUEST_BASE, 12);
    CHECK(r.x[0] == 0 && r.x[1] == 42 && r.x[2] == 3 && r.x[3] == 0,
        "command result");
    CHECK(setElr == ELR && setSpsr == SPSR_UNMASKED, "return state restored");
    CHECK(fpDepth == 0 && !irqOn, "FP restored, IRQs back to EL1");

    cmdRc = -1;
    hvc(FWTPM_HVC_COMMAND, GUEST_BASE, 12);
    CHECK(r.x[0] == (uint64_t)FWTPM_HVC_E_FAILURE && r.x[1] == 0,
        "command failure");
    cmdRc = 0;

    /* a caller with interrupts masked is not preempted */
    irqOnCount = 0;
    curSpsr = SPSR_MASKED;
    hvc(FWTPM_HVC_COMMAND, GUEST_BASE, 12);
    CHECK(irqOnCount == 0, "IRQs not routed to EL2 for a masked caller");
    curSpsr = SPSR_UNMASKED;
    hvc(FWTPM_HVC_COMMAND, GUEST_BASE, 12);
    CHECK(irqOnCount == 1, "IRQs routed to EL2 for an unmasked caller");
}

static void test_preempt(void)
{
    int runs = jobRuns;

    hvc(FWTPM_HVC_RESUME, 0, 0);
    CHECK(r.x[0] == (uint64_t)FWTPM_HVC_E_INVALID, "resume with none parked");

    cmdRsp = 77;
    parkNext = 1;
    hvc(FWTPM_HVC_COMMAND, GUEST_BASE, 12);
    CHECK(r.x[0] == FWTPM_HVC_PREEMPTED, "command parked");
    CHECK(setElr == ELR && fpDepth == 0 && !irqOn, "state restored on park");

    /* another core while parked */
    curCpu = 2;
    hvc(FWTPM_HVC_COMMAND, GUEST_BASE, 12);
    CHECK(r.x[0] == (uint64_t)FWTPM_HVC_E_BUSY, "busy while parked");
    fwtpmNvFlags = FWTPM_HVC_NV_PERSISTENT;
    hvc(FWTPM_HVC_NV_EXPORT, GUEST_BASE, 0x1000);
    CHECK(r.x[0] == (uint64_t)FWTPM_HVC_E_BUSY, "export busy while parked");

    /* any core can resume it, and it can park again */
    hvc(FWTPM_HVC_RESUME, 0, 0);
    CHECK(r.x[0] == FWTPM_HVC_PREEMPTED, "parked again");
    parkNext = 0;
    hvc(FWTPM_HVC_RESUME, 0, 0);
    CHECK(r.x[0] == 0 && r.x[1] == 77, "resumed to the end");
    CHECK(jobRuns == runs + 1, "the job ran once");
    hvc(FWTPM_HVC_RESUME, 0, 0);
    CHECK(r.x[0] == (uint64_t)FWTPM_HVC_E_INVALID, "second resume refused");
    curCpu = PLAT_MAX_CPUS;
    hvc(FWTPM_HVC_RESUME, 0, 0);
    CHECK(r.x[0] == (uint64_t)FWTPM_HVC_E_INVALID, "resume, bad core");
    curCpu = 0;
    hvc(FWTPM_HVC_COMMAND, GUEST_BASE, 12);
    CHECK(r.x[0] == 0, "idle again");
}

static void test_export(void)
{
    int before = exportCalls;

    fwtpmNvFlags = 0;
    hvc(FWTPM_HVC_NV_EXPORT, GUEST_BASE, 0x1000);
    CHECK(r.x[0] == (uint64_t)FWTPM_HVC_E_NOT_SUPPORTED, "volatile export");
    fwtpmNvFlags = FWTPM_HVC_NV_PERSISTENT;
    hvc(FWTPM_HVC_NV_EXPORT, GUEST_BASE, 0);
    CHECK(r.x[0] == (uint64_t)FWTPM_HVC_E_INVALID &&
        r.x[1] == rpiNvExportMax, "empty export buffer");
    hvc(FWTPM_HVC_NV_EXPORT, GUEST_BASE, rpiNvExportMax + 1);
    CHECK(r.x[0] == (uint64_t)FWTPM_HVC_E_INVALID, "export buffer too big");
    hvc(FWTPM_HVC_NV_EXPORT, GUEST_BASE + 8, 0x1000);
    CHECK(r.x[0] == (uint64_t)FWTPM_HVC_E_INVALID, "unaligned export");
    CHECK(exportCalls == before, "no refused export ran");

    exportRc = FWTPM_HVC_NV_E_SIZE;
    exportSz = 0x3000;
    hvc(FWTPM_HVC_NV_EXPORT, GUEST_BASE, 0x1000);
    CHECK(r.x[0] == (uint64_t)FWTPM_HVC_E_INVALID && r.x[1] == 0x3000,
        "too small: size needed");
    exportRc = 0;
    exportGen = 17;
    hvc(FWTPM_HVC_NV_EXPORT, GUEST_BASE, 0x4000);
    CHECK(r.x[0] == 0 && r.x[1] == 0x3000 && r.x[2] == 17,
        "export result and generation");
    exportRc = -1;
    hvc(FWTPM_HVC_NV_EXPORT, GUEST_BASE, 0x4000);
    CHECK(r.x[0] == (uint64_t)FWTPM_HVC_E_FAILURE, "export failure");
}

int main(void)
{
    test_info();
    test_command_args();
    test_command();
    test_preempt();
    test_export();
    if (failures != 0) {
        printf("test_hvc: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_hvc: PASS\n");
    return 0;
}
