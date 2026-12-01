/* el2.h
 *
 * EL2 monitor core: stage-1 map for the monitor, stage-2 map for the EL1
 * payload, and the trap handlers.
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

#ifndef RPI_EL2_H
#define RPI_EL2_H

#include <stdint.h>

/* General registers of the EL1 payload, saved on the EL2 stack by the
 * lower-EL synchronous vector (startup.S relies on this layout). */
struct el2_regs {
    uint64_t x[31];
    uint64_t pad;
};

/* FP/SIMD state as el2_fp_save() stores it: q0-q31, then FPCR and FPSR. */
#define EL2_FP_STATE_SIZE   (32 * 16 + 16)
#define EL2_SPSR_I          (1ULL << 7)

/* Boot core, MMU off: build the EL2 stage-1 and the stage-2 tables. */
void el2_tables_init(void);
/* Every core: EL2 MMU and caches on, stage-2 and traps armed. */
void el2_cpu_init(int bootCpu);

/* Core number of the calling CPU (MPIDR Aff1). */
int el2_cpu_id(void);
/* Non-zero when [ipa, ipa + len) is payload RAM that the monitor may read
 * and write on the payload's behalf: mapped at EL2 and outside the regions
 * hidden from the payload. */
int el2_guest_range_ok(uint64_t ipa, uint64_t len);

/* Stops with a console message unless the device tree tells the payload to
 * stay out of the monitor's memory, which stage-2 does not map. */
void el2_require_reserved(void *fdt);
/* Read the RAM ranges from the device tree; payload buffers must lie in one
 * of them. Halts when there is none. Boot core, before the payload starts. */
void el2_ram_init(void *fdt);

/* Unmap one page of the device gigabytes (PLAT_IO_GB0, PLAT_IO_GB1 in
 * soc/<soc>/platform.h) in stage 2; a payload access to it then aborts.
 * Pages in up to twelve different 2 MB blocks can be unmapped. Boot core,
 * before the payload starts. */
int el2_stage2_trap_page(uint64_t ipa);
/* The same for every page that [ipa, ipa + len) touches. */
int el2_stage2_hide(uint64_t ipa, uint64_t len);
/* Handles a payload access of size bytes at ipa to a trapped page: stores
 * *val, or loads into it. Returns 1 when handled (the instruction is then
 * skipped), 0 to give the payload an abort. */
typedef int (*el2_trap_fn)(uint64_t ipa, unsigned int size, int write,
    uint64_t *val);
/* Unmap the page holding ipa and send the payload's data accesses to it to
 * fn. Boot core, before the payload starts. */
int el2_stage2_trap(uint64_t ipa, el2_trap_fn fn);
/* Decode a trapped access from its syndrome and run it through fn (mmio.c). */
int el2_mmio_emulate(struct el2_regs *r, uint64_t esr, uint64_t ipa,
    el2_trap_fn fn);
/* A device access of size bytes at a, done by the monitor; returns what a
 * load read. */
uint64_t el2_mmio_pass(uint64_t a, unsigned int size, int write, uint64_t v);

/* Clean (and with inval, also invalidate) the data cache over a range to the
 * point of coherency, for memory another observer reads or writes without
 * going through this core's caches: the VPU firmware, or a payload that
 * starts with its MMU off. */
void el2_dcache_clean(const void *addr, uint64_t len, int inval);
/* Deliver physical IRQs to EL2 (on) or leave them to the payload (off). */
void el2_irq_to_el2(int on);
/* Where and how the current trap returns to the payload. */
void el2_return_state_get(uint64_t *elr, uint64_t *spsr);
void el2_return_state_set(uint64_t elr, uint64_t spsr);

/* A monitor job that can be parked (startup.S). */
struct el2_co {
    uint64_t host[13];
    uint64_t jobSp;
};
int el2_co_start(struct el2_co *co, void (*fn)(void *), void *arg,
    void *stackTop);
int el2_co_resume(struct el2_co *co);

/* startup.S */
void el2_fp_save(void *state);
void el2_fp_restore(const void *state);
void el2_enter_el1(uint64_t entry, uint64_t arg) __attribute__((noreturn));
void el2_smc_forward(struct el2_regs *r);
void el2_secondary_entry(void);

/* Called from startup.S */
void el2_secondary_main(void) __attribute__((noreturn));
void el2_lower_sync(struct el2_regs *r);
void el2_panic(uint64_t esr, uint64_t elr, uint64_t far, uint64_t vec)
    __attribute__((noreturn));

/* Provided by the application: handle an HVC from the payload. */
void el2_handle_hvc(struct el2_regs *r);

/* Record the EL1 entry of a core being started (-1 when one is pending) and
 * drop the record when the start failed. */
int el2_cpu_boot_claim(unsigned int cpu, uint64_t entry, uint64_t ctx);
void el2_cpu_boot_release(unsigned int cpu);

/* Provided by soc/<soc>/smp.c: a trapped SMC from the payload; an HVC the
 * SoC code answers itself (returns 1); last step before the boot core
 * enters EL1 (-1: the payload must not start). */
void soc_handle_smc(struct el2_regs *r);
int soc_handle_hvc(struct el2_regs *r);
int soc_smp_init(void *fdt);

#endif /* RPI_EL2_H */
