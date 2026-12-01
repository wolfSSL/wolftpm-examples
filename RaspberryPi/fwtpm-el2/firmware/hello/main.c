/* main.c
 *
 * Stage-2 experiment with no TPM: boot the Linux Image that follows the
 * monitor at EL1, with the monitor's memory hidden from it. Proves the EL2
 * world switch, PSCI secondary bring-up through the monitor and the hidden
 * region before the wolfTPM fwTPM is added.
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
#include "uart.h"

#define ARM64_IMAGE_MAGIC   0x644d5241U /* "ARM\x64" at offset 56 */
#define SMCCC_NOT_SUPPORTED ((uint64_t)-1)

void main(void *fdt);

void el2_handle_hvc(struct el2_regs *r)
{
    r->x[0] = SMCCC_NOT_SUPPORTED;
}

void main(void *fdt)
{
    const uint32_t *image = (const uint32_t *)(uintptr_t)PAYLOAD_BASE;
    uint64_t v;

    uart_init();
    uart_puts("\nwolfTPM EL2 monitor, " PLAT_NAME ": stage-2 test\n");
    __asm__ volatile("mrs %0, midr_el1" : "=r"(v));
    uart_puts("el2: MIDR ");
    uart_hex(v);
    __asm__ volatile("mrs %0, id_aa64mmfr0_el1" : "=r"(v));
    uart_puts(" PARange ");
    uart_dec(v & 0xf);
    uart_puts(" fdt ");
    uart_hex((uint64_t)(uintptr_t)fdt);
    uart_puts("\n");

    el2_tables_init();
    el2_cpu_init(1);
    el2_require_reserved(fdt);
#ifdef EL2_MONITOR_VISIBLE
    uart_puts("el2: stage-2 on, monitor left mapped\n");
#else
    uart_puts("el2: stage-2 on, hidden 0x0-");
    uart_hex(PLAT_FW_SIZE - 1);
    uart_puts(" ");
    uart_hex(MONITOR_BASE);
    uart_puts("-");
    uart_hex(PAYLOAD_BASE - 1);
    uart_puts("\n");
#endif

    if (image[14] != ARM64_IMAGE_MAGIC) {
        uart_puts("el2: no arm64 Image at ");
        uart_hex(PAYLOAD_BASE);
        uart_puts("\n");
        return;
    }
    if (soc_smp_init(fdt) != 0) {
        uart_puts("el2: payload not started\n");
        return;
    }
    uart_puts("el2: cpu0 entering EL1 at ");
    uart_hex(PAYLOAD_BASE);
    uart_puts("\n");
    el2_enter_el1(PAYLOAD_BASE, (uint64_t)(uintptr_t)fdt);
}
