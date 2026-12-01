/* platform.h (BCM2712)
 *
 * Raspberry Pi Compute Module 5 (BCM2712, 4x Cortex-A76) addresses and the
 * EL2 monitor memory layout. Included from C and assembly.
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

#ifndef PLATFORM_H
#define PLATFORM_H

/* The peripherals sit above 4 GB: the "soc" bus is at 0x10_7c000000. */
#define PLAT_UART_BASE     0x107d001000 /* PL011, debug UART */
/* 115200 from the fixed 9.216 MHz debug UART clock */
#define PLAT_UART_IBRD       5
#define PLAT_UART_FBRD       0
#define PLAT_PM_BASE         0x107d200000 /* PM / watchdog */
#define PLAT_RNG_BASE        0x107d208000 /* RNG200 */
#define PLAT_MBOX_BASE       0x107c013880 /* VPU mailbox */

/* The EEPROM bootloader loads the kernel= image to kernel_address and its
 * BL31 enters it at EL2. The monitor owns [MONITOR_BASE, +MONITOR_SIZE) and
 * the EL1 payload (a Linux Image) follows it in the same file. Both values
 * must be multiples of 2 MB: the region is hidden with 2 MB stage-2 blocks
 * and the payload needs 2 MB alignment. */
#define MONITOR_BASE            0x00200000
#ifndef MONITOR_SIZE
#define MONITOR_SIZE            0x00400000
#endif
#define PAYLOAD_BASE            (MONITOR_BASE + MONITOR_SIZE)

/* RAM below 0x80000 holds the built-in BL31 (EL3); the firmware device tree
 * already reserves it (atf@0, no-map). */
#define PLAT_FW_SIZE            0x00080000

/* The two 1 GB blocks of device space: AXI (PCIe, DMA, V3D) and SoC (UART,
 * PM, RNG, mailbox, GIC). */
#define PLAT_IO_GB0             0x40
#define PLAT_IO_GB1             0x41

#define PLAT_TIMER_HZ           54000000ULL
#define PLAT_NAME               "CM5 (BCM2712)"

#define PLAT_MAX_CPUS           4
#define PLAT_MPIDR_CPU_SHIFT    8          /* core number in MPIDR Aff1 */
#ifndef EL2_STACK_SIZE
#define EL2_STACK_SIZE          0x4000
#endif

#endif /* PLATFORM_H */
