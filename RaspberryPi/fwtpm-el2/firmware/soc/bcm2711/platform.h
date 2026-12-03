/* platform.h (BCM2711)
 *
 * Raspberry Pi Compute Module 4 (BCM2711, 4x Cortex-A72) addresses and the
 * EL2 monitor memory layout, with the peripherals in low-peripheral mode
 * (0xfc000000-0xffffffff). Included from C and assembly.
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

#define PLAT_UART_BASE          0xfe201000 /* PL011 UART0, GPIO14/15 with
                                            * dtoverlay=disable-bt */
/* 115200 from the firmware's 48 MHz UART clock: 26 + 3/64 */
#define PLAT_UART_IBRD          26
#define PLAT_UART_FBRD          3
#define PLAT_RNG_BASE           0xfe104000 /* RNG200 */
#define PLAT_MBOX_BASE          0xfe00b880 /* VPU mailbox */
/* The VPU sees the first 1 GB of RAM at bus address 0xc0000000. */
#define PLAT_MBOX_BUS_ALIAS     0xc0000000U
/* The eMMC 1.8 V regulator is on a firmware-driven expander GPIO, so the
 * mailbox guard passes the GPIO tags. */
#define PLAT_MBOX_GPIO_TAGS
/* The VPU firmware reads the RNG200 too: never reset it. */
#define PLAT_RNG_SHARED

/* The firmware loads the kernel= image to kernel_address and armstub8
 * enters it at EL2. See the BCM2712 header for the layout rules. */
#define MONITOR_BASE            0x00200000
#ifndef MONITOR_SIZE
#define MONITOR_SIZE            0x00400000
#endif
#define PAYLOAD_BASE            (MONITOR_BASE + MONITOR_SIZE)

/* The first page holds armstub8 and the spin table the other cores wait
 * on (memreserved by the firmware device tree). */
#define PLAT_FW_SIZE            0x00001000
#define PLAT_SPIN_TABLE         0xd8       /* release address of core n at
                                            * 0xd8 + 8n */

/* The top gigabyte holds RAM below the peripherals. */
#define PLAT_IO_GB0             0x3
#define PLAT_IO_BASE            0xfc000000ULL

#define PLAT_TIMER_HZ           54000000ULL
#define PLAT_NAME               "CM4 (BCM2711)"

#define PLAT_MAX_CPUS           4
#define PLAT_MPIDR_CPU_SHIFT    0          /* core number in MPIDR Aff0 */
#ifndef EL2_STACK_SIZE
#define EL2_STACK_SIZE          0x4000
#endif

#endif /* PLATFORM_H */
