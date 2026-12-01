/* hvc.c
 *
 * HVC entry of the Raspberry Pi EL2 monitor. Built without FP/SIMD use, like
 * the rest of the trap path: it checks the request, saves the payload's vector
 * registers and only then enters the fwTPM, which is free to use them.
 *
 * The command runs as a parkable job. While it runs, physical IRQs are
 * delivered to EL2; the first one parks the job and the call returns
 * FWTPM_HVC_PREEMPTED, so the payload takes its interrupt and then resumes
 * the command. A long command such as RSA key generation therefore does not
 * hold a CPU with interrupts off.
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
#include "fwtpm_hvc.h"
#ifdef RPI_NV
#include "nv.h"
#define HVC_NV_GENERATION   __atomic_load_n(&rpiNvGeneration, __ATOMIC_RELAXED)
#define HVC_NV_EXPORT_MAX   rpiNvExportMax
#else
#define HVC_NV_GENERATION   0
#define HVC_NV_EXPORT_MAX   0
#define NV_E_SIZE           (-23)
#endif

#define HVC_JOB_STACK_SIZE  0x10000

enum {
    HVC_IDLE = 0,
    HVC_RUNNING,    /* a core is inside the job */
    HVC_PARKED      /* the job waits for FWTPM_HVC_RESUME */
};

static uint8_t hvcFpState[PLAT_MAX_CPUS][EL2_FP_STATE_SIZE]
    __attribute__((aligned(16)));
static uint8_t hvcJobStack[HVC_JOB_STACK_SIZE] __attribute__((aligned(16)));
static struct el2_co hvcCo;
static int hvcState;
enum {
    HVC_JOB_COMMAND = 0,
    HVC_JOB_NV_EXPORT
};

static struct {
    void *buf;
    unsigned int kind;
    unsigned int inSz;      /* command size, or export buffer size */
    unsigned int outSz;     /* response or image size */
    unsigned long long gen; /* NV generation of an exported image */
    int rc;
} hvcJob;

static int hvc_state_change(int from, int to)
{
    return __atomic_compare_exchange_n(&hvcState, &from, to, 0,
        __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
}

static void hvc_job(void *arg)
{
    (void)arg;
#ifdef RPI_NV
    if (hvcJob.kind == HVC_JOB_NV_EXPORT)
        hvcJob.rc = fwtpm_hvc_nv_export(hvcJob.buf, hvcJob.inSz,
            &hvcJob.outSz, &hvcJob.gen);
    else
#endif
        hvcJob.rc = fwtpm_hvc_command(hvcJob.buf, hvcJob.inSz,
            &hvcJob.outSz);
}

/* Run or continue the job on this core. The caller holds HVC_RUNNING. */
static void hvc_run(struct el2_regs *r, int resume)
{
    uint64_t elr, spsr;
    int cpu = el2_cpu_id();
    int parked;

    /* An IRQ taken at EL2 replaces the payload's return state. */
    el2_return_state_get(&elr, &spsr);
    el2_fp_save(hvcFpState[cpu]);
    /* A caller with interrupts masked could not take the interrupt that
     * parked the job, and every resume would park again at once. */
    if ((spsr & EL2_SPSR_I) == 0)
        el2_irq_to_el2(1);
    if (resume)
        parked = el2_co_resume(&hvcCo);
    else
        parked = el2_co_start(&hvcCo, hvc_job, (void *)0,
            hvcJobStack + sizeof(hvcJobStack));
    el2_irq_to_el2(0);
    el2_fp_restore(hvcFpState[cpu]);
    el2_return_state_set(elr, spsr);

    r->x[1] = 0;
    r->x[2] = HVC_NV_GENERATION;
    if (parked) {
        __atomic_store_n(&hvcState, HVC_PARKED, __ATOMIC_RELEASE);
        r->x[0] = FWTPM_HVC_PREEMPTED;
        return;
    }
    if (hvcJob.kind == HVC_JOB_NV_EXPORT && hvcJob.rc == NV_E_SIZE) {
        r->x[0] = (uint64_t)FWTPM_HVC_E_INVALID;
        r->x[1] = hvcJob.outSz;
    }
    else if (hvcJob.rc != 0) {
        r->x[0] = (uint64_t)FWTPM_HVC_E_FAILURE;
    }
    else {
        r->x[0] = 0;
        r->x[1] = hvcJob.outSz;
        if (hvcJob.kind == HVC_JOB_NV_EXPORT)
            r->x[2] = hvcJob.gen;
    }
    __atomic_store_n(&hvcState, HVC_IDLE, __ATOMIC_RELEASE);
}

static void hvc_command(struct el2_regs *r)
{
    uint64_t ipa = r->x[1];
    uint64_t cmdSz = r->x[2];

    r->x[1] = 0;
    r->x[2] = HVC_NV_GENERATION;
    if ((ipa & 0xfff) != 0 || cmdSz > FWTPM_HVC_BUF_SIZE ||
            el2_cpu_id() >= PLAT_MAX_CPUS ||
            !el2_guest_range_ok(ipa, FWTPM_HVC_BUF_SIZE)) {
        r->x[0] = (uint64_t)FWTPM_HVC_E_INVALID;
        return;
    }
    /* A waiter would spin at EL2 for as long as the other command takes,
     * so the payload is told to come back. */
    if (!hvc_state_change(HVC_IDLE, HVC_RUNNING)) {
        r->x[0] = (uint64_t)FWTPM_HVC_E_BUSY;
        return;
    }
    hvcJob.buf = (void *)(uintptr_t)ipa;
    hvcJob.kind = HVC_JOB_COMMAND;
    hvcJob.inSz = (unsigned int)cmdSz;
    hvcJob.outSz = 0;
    hvcJob.rc = -1;
    hvc_run(r, 0);
}

static void hvc_nv_export(struct el2_regs *r)
{
    uint64_t ipa = r->x[1];
    uint64_t size = r->x[2];

    r->x[1] = 0;
    r->x[2] = HVC_NV_GENERATION;
    if ((fwtpmNvFlags & FWTPM_HVC_NV_PERSISTENT) == 0) {
        r->x[0] = (uint64_t)FWTPM_HVC_E_NOT_SUPPORTED;
        return;
    }
    if ((ipa & 0xfff) != 0 || size == 0 || size > HVC_NV_EXPORT_MAX ||
            el2_cpu_id() >= PLAT_MAX_CPUS || !el2_guest_range_ok(ipa, size)) {
        r->x[0] = (uint64_t)FWTPM_HVC_E_INVALID;
        r->x[1] = HVC_NV_EXPORT_MAX;
        return;
    }
    if (!hvc_state_change(HVC_IDLE, HVC_RUNNING)) {
        r->x[0] = (uint64_t)FWTPM_HVC_E_BUSY;
        return;
    }
    hvcJob.buf = (void *)(uintptr_t)ipa;
    hvcJob.kind = HVC_JOB_NV_EXPORT;
    hvcJob.inSz = (unsigned int)size;
    hvcJob.outSz = 0;
    hvcJob.gen = 0;
    hvcJob.rc = -1;
    hvc_run(r, 0);
}

static void hvc_resume(struct el2_regs *r)
{
    r->x[1] = 0;
    r->x[2] = HVC_NV_GENERATION;
    if (el2_cpu_id() >= PLAT_MAX_CPUS ||
            !hvc_state_change(HVC_PARKED, HVC_RUNNING)) {
        r->x[0] = (uint64_t)FWTPM_HVC_E_INVALID;
        return;
    }
    hvc_run(r, 1);
}

void el2_handle_hvc(struct el2_regs *r)
{
    switch ((uint32_t)r->x[0]) {
        case FWTPM_HVC_INFO:
            r->x[0] = 0;
            r->x[1] = FWTPM_HVC_MAGIC;
            r->x[2] = FWTPM_HVC_VERSION;
            r->x[3] = FWTPM_HVC_BUF_SIZE;
            break;
        case FWTPM_HVC_NV_INFO:
            r->x[0] = 0;
            r->x[1] = fwtpmNvFlags;
            r->x[2] = (fwtpmNvFlags & FWTPM_HVC_NV_PERSISTENT) ?
                HVC_NV_EXPORT_MAX : 0;
            r->x[3] = 0;
            break;
        case FWTPM_HVC_COMMAND:
            hvc_command(r);
            r->x[3] = 0;
            break;
        case FWTPM_HVC_RESUME:
            hvc_resume(r);
            r->x[3] = 0;
            break;
        case FWTPM_HVC_NV_EXPORT:
            hvc_nv_export(r);
            r->x[3] = 0;
            break;
        default:
            r->x[0] = (uint64_t)FWTPM_HVC_E_NOT_SUPPORTED;
            break;
    }
}
