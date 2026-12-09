/* startup.S
 *
 * Entry, exception vectors and world-switch stubs for the Raspberry Pi EL2
 * monitor.
 *
 * The Raspberry Pi firmware only enters a 64-bit image that carries the Linux
 * arm64 image header, and runs it in place at kernel_address (0x200000) at
 * EL2 with the MMU off and the firmware device tree in x0. Only core 0
 * arrives here. The others enter at el2_secondary_entry, so that no core
 * reaches EL1 without stage-2: on CM5 when the payload's PSCI CPU_ON reaches
 * the built-in BL31, on CM4 when the monitor releases them from the boot
 * stub's spin table (soc/<soc>/smp.c).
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

    .section ".boot", "ax"
    .global _start
_start:
    b       el2_entry
    .long   0
    .quad   0                   /* text_offset */
    .quad   MONITOR_SIZE        /* image_size: host/mkimage.py adds the payload */
    .quad   0x2                 /* flags: LE, 4 KB pages, base near DRAM start */
    .quad   0
    .quad   0
    .quad   0
    .ascii  "ARM\x64"
    .long   0

el2_entry:
    mov     x21, x0
    /* The image is linked at MONITOR_BASE and is not position independent. */
    adr     x2, _start
    ldr     x3, =_start
    cmp     x2, x3
    b.ne    el2_halt
    mrs     x2, CurrentEL
    cmp     x2, #(2 << 2)
    b.ne    el2_halt
    mrs     x3, mpidr_el1
    ubfx    x3, x3, #PLAT_MPIDR_CPU_SHIFT, #8
    cbnz    x3, el2_halt
    bl      el2_cpu_setup

    ldr     x2, =__bss_start
    ldr     x3, =__bss_end
1:  cmp     x2, x3
    b.hs    2f
    str     xzr, [x2], #8
    b       1b
2:  mov     x0, x21
    bl      main
el2_halt:
    wfi
    b       el2_halt

/* Stack for this core (the core number from MPIDR), vectors, no FP traps.
 * Reads no data memory: it runs with the caches off, when another core's
 * cached writes are not visible yet. Clobbers x2-x4. */
el2_cpu_setup:
    mrs     x3, mpidr_el1
    ubfx    x3, x3, #PLAT_MPIDR_CPU_SHIFT, #8
    add     x3, x3, #1
    mov     x4, #EL2_STACK_SIZE
    ldr     x2, =el2_stacks
    madd    x2, x3, x4, x2
    mov     sp, x2
    mov     x2, #0x33ff
    msr     cptr_el2, x2
    ldr     x2, =el2_vectors
    msr     vbar_el2, x2
    isb
    ret

    .global el2_secondary_entry
el2_secondary_entry:
    bl      el2_cpu_setup
    bl      el2_secondary_main
    b       el2_halt

/* void el2_enter_el1(uint64_t entry, uint64_t arg): leave EL2 for EL1h with
 * interrupts masked, arg in x0, and this core's EL2 stack empty. */
    .global el2_enter_el1
el2_enter_el1:
    mov     x19, x0
    mov     x20, x1
    bl      el2_cpu_setup
    msr     elr_el2, x19
    mov     x2, #0x3c5
    msr     spsr_el2, x2
    /* Leave nothing of the monitor's (key material from HKDF, seeds) in
     * the registers the payload can read. */
    movi    v0.2d, #0
    movi    v1.2d, #0
    movi    v2.2d, #0
    movi    v3.2d, #0
    movi    v4.2d, #0
    movi    v5.2d, #0
    movi    v6.2d, #0
    movi    v7.2d, #0
    movi    v8.2d, #0
    movi    v9.2d, #0
    movi    v10.2d, #0
    movi    v11.2d, #0
    movi    v12.2d, #0
    movi    v13.2d, #0
    movi    v14.2d, #0
    movi    v15.2d, #0
    movi    v16.2d, #0
    movi    v17.2d, #0
    movi    v18.2d, #0
    movi    v19.2d, #0
    movi    v20.2d, #0
    movi    v21.2d, #0
    movi    v22.2d, #0
    movi    v23.2d, #0
    movi    v24.2d, #0
    movi    v25.2d, #0
    movi    v26.2d, #0
    movi    v27.2d, #0
    movi    v28.2d, #0
    movi    v29.2d, #0
    movi    v30.2d, #0
    movi    v31.2d, #0
    msr     fpsr, xzr
    msr     fpcr, xzr
    mov     x0, x20
    mov     x1, xzr
    mov     x2, xzr
    mov     x3, xzr
    mov     x4, xzr
    mov     x5, xzr
    mov     x6, xzr
    mov     x7, xzr
    mov     x8, xzr
    mov     x9, xzr
    mov     x10, xzr
    mov     x11, xzr
    mov     x12, xzr
    mov     x13, xzr
    mov     x14, xzr
    mov     x15, xzr
    mov     x16, xzr
    mov     x17, xzr
    mov     x18, xzr
    mov     x19, xzr
    mov     x20, xzr
    mov     x21, xzr
    mov     x22, xzr
    mov     x23, xzr
    mov     x24, xzr
    mov     x25, xzr
    mov     x26, xzr
    mov     x27, xzr
    mov     x28, xzr
    mov     x29, xzr
    mov     x30, xzr
    isb
    eret

/* void el2_smc_forward(struct el2_regs *r): issue the payload's SMC to EL3
 * with x0-x17 from r and store x0-x17 back (SMCCC 1.2 register use). */
    .global el2_smc_forward
el2_smc_forward:
    stp     x29, x30, [sp, #-32]!
    str     x19, [sp, #16]
    mov     x19, x0
    ldp     x2, x3, [x19, #16]
    ldp     x4, x5, [x19, #32]
    ldp     x6, x7, [x19, #48]
    ldp     x8, x9, [x19, #64]
    ldp     x10, x11, [x19, #80]
    ldp     x12, x13, [x19, #96]
    ldp     x14, x15, [x19, #112]
    ldp     x16, x17, [x19, #128]
    ldp     x0, x1, [x19, #0]
    smc     #0
    stp     x0, x1, [x19, #0]
    stp     x2, x3, [x19, #16]
    stp     x4, x5, [x19, #32]
    stp     x6, x7, [x19, #48]
    stp     x8, x9, [x19, #64]
    stp     x10, x11, [x19, #80]
    stp     x12, x13, [x19, #96]
    stp     x14, x15, [x19, #112]
    stp     x16, x17, [x19, #128]
    ldr     x19, [sp, #16]
    ldp     x29, x30, [sp], #32
    ret

/* void el2_fp_save(void *state), void el2_fp_restore(const void *state):
 * the payload's FP/SIMD registers around monitor code that uses them. The
 * save also gives the monitor a default FPCR. */
    .global el2_fp_save
el2_fp_save:
    stp     q0, q1, [x0, #0]
    stp     q2, q3, [x0, #32]
    stp     q4, q5, [x0, #64]
    stp     q6, q7, [x0, #96]
    stp     q8, q9, [x0, #128]
    stp     q10, q11, [x0, #160]
    stp     q12, q13, [x0, #192]
    stp     q14, q15, [x0, #224]
    stp     q16, q17, [x0, #256]
    stp     q18, q19, [x0, #288]
    stp     q20, q21, [x0, #320]
    stp     q22, q23, [x0, #352]
    stp     q24, q25, [x0, #384]
    stp     q26, q27, [x0, #416]
    stp     q28, q29, [x0, #448]
    stp     q30, q31, [x0, #480]
    mrs     x1, fpcr
    mrs     x2, fpsr
    str     x1, [x0, #512]
    str     x2, [x0, #520]
    msr     fpcr, xzr
    ret

    .global el2_fp_restore
el2_fp_restore:
    ldp     q0, q1, [x0, #0]
    ldp     q2, q3, [x0, #32]
    ldp     q4, q5, [x0, #64]
    ldp     q6, q7, [x0, #96]
    ldp     q8, q9, [x0, #128]
    ldp     q10, q11, [x0, #160]
    ldp     q12, q13, [x0, #192]
    ldp     q14, q15, [x0, #224]
    ldp     q16, q17, [x0, #256]
    ldp     q18, q19, [x0, #288]
    ldp     q20, q21, [x0, #320]
    ldp     q22, q23, [x0, #352]
    ldp     q24, q25, [x0, #384]
    ldp     q26, q27, [x0, #416]
    ldp     q28, q29, [x0, #448]
    ldp     q30, q31, [x0, #480]
    ldr     x1, [x0, #512]
    ldr     x2, [x0, #520]
    msr     fpcr, x1
    msr     fpsr, x2
    ret

/* One monitor job (an fwTPM command) runs as a coroutine on its own stack so
 * that it can be parked when an interrupt for the payload arrives.
 *
 * struct el2_co: x19-x30 and sp of the code that started or resumed the job
 * (13 slots), then the job's stack pointer while it is parked.
 *
 * int el2_co_start(struct el2_co *co, void (*fn)(void *), void *arg,
 *                  void *stackTop)
 * int el2_co_resume(struct el2_co *co)
 * Both return 0 when fn has returned and 1 when the job was parked. Interrupts
 * are unmasked while the job runs; they are only delivered to EL2, and so
 * only park the job, while HCR_EL2.IMO is set. */
.macro CO_SAVE_HOST
    stp     x19, x20, [x0, #0]
    stp     x21, x22, [x0, #16]
    stp     x23, x24, [x0, #32]
    stp     x25, x26, [x0, #48]
    stp     x27, x28, [x0, #64]
    stp     x29, x30, [x0, #80]
    mov     x9, sp
    str     x9, [x0, #96]
    msr     tpidr_el2, x0
.endm

    .global el2_co_start
el2_co_start:
    CO_SAVE_HOST
    mov     sp, x3
    mov     x19, x0
    mov     x0, x2
    msr     daifclr, #2
    blr     x1
    msr     daifset, #2
    mov     x0, x19
    mov     x1, #0
el2_co_to_host:
    ldp     x19, x20, [x0, #0]
    ldp     x21, x22, [x0, #16]
    ldp     x23, x24, [x0, #32]
    ldp     x25, x26, [x0, #48]
    ldp     x27, x28, [x0, #64]
    ldp     x29, x30, [x0, #80]
    ldr     x9, [x0, #96]
    mov     sp, x9
    mov     x0, x1
    ret

/* Frame on the job's stack while it is parked: x0-x30, ELR_EL2, SPSR_EL2,
 * then the FP/SIMD state. */
#define CO_FRAME_FP     272
#define CO_FRAME_SIZE   (CO_FRAME_FP + 528)

    .global el2_co_resume
el2_co_resume:
    CO_SAVE_HOST
    ldr     x9, [x0, #104]
    mov     sp, x9
    add     x0, sp, #CO_FRAME_FP
    bl      el2_fp_restore
    ldp     x1, x2, [sp, #248]
    msr     elr_el2, x1
    msr     spsr_el2, x2
    ldp     x0, x1, [sp, #0]
    ldp     x2, x3, [sp, #16]
    ldp     x4, x5, [sp, #32]
    ldp     x6, x7, [sp, #48]
    ldp     x8, x9, [sp, #64]
    ldp     x10, x11, [sp, #80]
    ldp     x12, x13, [sp, #96]
    ldp     x14, x15, [sp, #112]
    ldp     x16, x17, [sp, #128]
    ldp     x18, x19, [sp, #144]
    ldp     x20, x21, [sp, #160]
    ldp     x22, x23, [sp, #176]
    ldp     x24, x25, [sp, #192]
    ldp     x26, x27, [sp, #208]
    ldp     x28, x29, [sp, #224]
    ldr     x30, [sp, #240]
    add     sp, sp, #CO_FRAME_SIZE
    eret

/* IRQ taken at EL2: an interrupt for the payload arrived while a job was
 * running. It is left pending and unacknowledged; the job is parked and the
 * code that started it gets 1, so the payload can take the interrupt. */
el2_co_irq:
    sub     sp, sp, #CO_FRAME_SIZE
    stp     x0, x1, [sp, #0]
    stp     x2, x3, [sp, #16]
    stp     x4, x5, [sp, #32]
    stp     x6, x7, [sp, #48]
    stp     x8, x9, [sp, #64]
    stp     x10, x11, [sp, #80]
    stp     x12, x13, [sp, #96]
    stp     x14, x15, [sp, #112]
    stp     x16, x17, [sp, #128]
    stp     x18, x19, [sp, #144]
    stp     x20, x21, [sp, #160]
    stp     x22, x23, [sp, #176]
    stp     x24, x25, [sp, #192]
    stp     x26, x27, [sp, #208]
    stp     x28, x29, [sp, #224]
    str     x30, [sp, #240]
    mrs     x1, elr_el2
    mrs     x2, spsr_el2
    stp     x1, x2, [sp, #248]
    add     x0, sp, #CO_FRAME_FP
    bl      el2_fp_save
    mrs     x0, tpidr_el2
    mov     x9, sp
    str     x9, [x0, #104]
    mov     x1, #1
    b       el2_co_to_host

el2_lower_sync_entry:
    sub     sp, sp, #256
    stp     x0, x1, [sp, #0]
    stp     x2, x3, [sp, #16]
    stp     x4, x5, [sp, #32]
    stp     x6, x7, [sp, #48]
    stp     x8, x9, [sp, #64]
    stp     x10, x11, [sp, #80]
    stp     x12, x13, [sp, #96]
    stp     x14, x15, [sp, #112]
    stp     x16, x17, [sp, #128]
    stp     x18, x19, [sp, #144]
    stp     x20, x21, [sp, #160]
    stp     x22, x23, [sp, #176]
    stp     x24, x25, [sp, #192]
    stp     x26, x27, [sp, #208]
    stp     x28, x29, [sp, #224]
    str     x30, [sp, #240]
    mov     x0, sp
    bl      el2_lower_sync
    ldp     x0, x1, [sp, #0]
    ldp     x2, x3, [sp, #16]
    ldp     x4, x5, [sp, #32]
    ldp     x6, x7, [sp, #48]
    ldp     x8, x9, [sp, #64]
    ldp     x10, x11, [sp, #80]
    ldp     x12, x13, [sp, #96]
    ldp     x14, x15, [sp, #112]
    ldp     x16, x17, [sp, #128]
    ldp     x18, x19, [sp, #144]
    ldp     x20, x21, [sp, #160]
    ldp     x22, x23, [sp, #176]
    ldp     x24, x25, [sp, #192]
    ldp     x26, x27, [sp, #208]
    ldp     x28, x29, [sp, #224]
    ldr     x30, [sp, #240]
    add     sp, sp, #256
    eret

el2_bad_vector:
    mrs     x0, esr_el2
    mrs     x1, elr_el2
    mrs     x2, far_el2
    bl      el2_panic
    b       el2_halt

.macro EL2_BAD idx
    .balign 128
    mov     x3, #\idx
    b       el2_bad_vector
.endm

/* The expected entries are a synchronous trap from the AArch64 payload and,
 * while a monitor job runs with HCR_EL2.IMO set, an IRQ at EL2. */
    .balign 2048
el2_vectors:
    EL2_BAD 0
    EL2_BAD 1
    EL2_BAD 2
    EL2_BAD 3
    EL2_BAD 4
    .balign 128
    b       el2_co_irq
    EL2_BAD 6
    EL2_BAD 7
    .balign 128
    b       el2_lower_sync_entry
    EL2_BAD 9
    EL2_BAD 10
    EL2_BAD 11
    EL2_BAD 12
    EL2_BAD 13
    EL2_BAD 14
    EL2_BAD 15

    .section ".bss", "aw", %nobits
    .balign 16
    .global el2_stacks
el2_stacks:
    .skip   PLAT_MAX_CPUS * EL2_STACK_SIZE
