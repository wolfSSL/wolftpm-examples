/* zcu102_mbv_board.h
 *
 * Board definition for the MicroBlaze V (RISC-V rv32imc) soft core in the
 * ZCU102 (xczu9eg) programmable logic, as built by fpga/build_mbv.tcl: 100 MHz
 * system clock from the Si570 user clock, AXI UARTLite on the PL UART (CP2108
 * interface 2), AXI Timer in 64-bit cascade mode, System Management Wizard, and
 * 1 MB of local BRAM at the reset vector. Override the values below if your
 * bitstream differs.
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

#ifndef ZCU102_MBV_BOARD_H
#define ZCU102_MBV_BOARD_H

#include <stdint.h>

/* MicroBlaze V core and AXI clock (Hz): clk_wiz output in fpga/build_mbv.tcl. */
#ifndef ZCU102_MBV_SYS_CLK_FREQ
#define ZCU102_MBV_SYS_CLK_FREQ      100000000UL
#endif

/* AXI peripheral base addresses (fpga/build_mbv.tcl address map). */
#ifndef ZCU102_MBV_UARTLITE0_BASE
#define ZCU102_MBV_UARTLITE0_BASE    0x40600000UL   /* PL UART (uart2_pl) */
#endif
#ifndef ZCU102_MBV_TIMER0_BASE
#define ZCU102_MBV_TIMER0_BASE       0x41C00000UL   /* 64-bit cascade mode */
#endif
#ifndef ZCU102_MBV_SYSMON_BASE
#define ZCU102_MBV_SYSMON_BASE       0x44A30000UL   /* SYSMONE1 */
#endif

/* Console: fixed-baud AXI UARTLite (115200 8N1, set in the bitstream). */
#ifndef ZCU102_MBV_CONSOLE_UART_BASE
#define ZCU102_MBV_CONSOLE_UART_BASE ZCU102_MBV_UARTLITE0_BASE
#endif
#ifndef ZCU102_MBV_CONSOLE_BAUD
#define ZCU102_MBV_CONSOLE_BAUD      115200UL
#endif

/* 1 MB local BRAM at the reset vector. */
#ifndef ZCU102_MBV_RAM_BASE
#define ZCU102_MBV_RAM_BASE          0x00000000UL
#endif

#endif /* ZCU102_MBV_BOARD_H */
