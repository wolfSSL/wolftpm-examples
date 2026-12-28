/* mbv_time.c
 *
 * Timekeeping for the MicroBlaze V soft core using the AXI Timer in cascade
 * mode: timers 0 and 1 form one free-running 64-bit up-counter at the AXI
 * clock, so long-running commands never lose a wrap.
 *
 * AXI Timer register map (offsets from ZCU102_MBV_TIMER0_BASE, PG079):
 *   0x00  TCSR0   control/status (controls both timers in cascade mode)
 *   0x04  TLR0    load register, low word
 *   0x08  TCR0    counter, low word
 *   0x10  TCSR1   control/status, timer 1 (only LOAD1 is used)
 *   0x14  TLR1    load register, high word
 *   0x18  TCR1    counter, high word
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

#include "mbv_time.h"
#include "zcu102_mbv_board.h"

#define TMR_TCSR0_OFFSET    0x00u
#define TMR_TLR0_OFFSET     0x04u
#define TMR_TCR0_OFFSET     0x08u
#define TMR_TCSR1_OFFSET    0x10u
#define TMR_TLR1_OFFSET     0x14u
#define TMR_TCR1_OFFSET     0x18u

#define TCSR_ARHT           0x00000010u   /* auto reload/hold */
#define TCSR_LOAD           0x00000020u   /* load counter from TLR */
#define TCSR_ENT            0x00000080u   /* enable timer */
#define TCSR_CASC           0x00000800u   /* cascade timers 0+1 to 64 bits */

static volatile uint32_t* tmr_reg(uint32_t offset)
{
    return (volatile uint32_t*)(ZCU102_MBV_TIMER0_BASE + offset);
}

void mbv_timer_init(void)
{
    *tmr_reg(TMR_TCSR0_OFFSET) = 0u;              /* disable */
    *tmr_reg(TMR_TLR0_OFFSET)  = 0u;
    *tmr_reg(TMR_TLR1_OFFSET)  = 0u;
    *tmr_reg(TMR_TCSR0_OFFSET) = TCSR_LOAD;       /* load 0 into both words */
    *tmr_reg(TMR_TCSR1_OFFSET) = TCSR_LOAD;
    *tmr_reg(TMR_TCSR1_OFFSET) = 0u;
    *tmr_reg(TMR_TCSR0_OFFSET) = TCSR_CASC | TCSR_ENT | TCSR_ARHT;
}

uint64_t mbv_ticks(void)
{
    uint32_t hi;
    uint32_t lo;
    uint32_t hi2;

    /* Re-read when the low word carried into the high word between reads. */
    do {
        hi  = *tmr_reg(TMR_TCR1_OFFSET);
        lo  = *tmr_reg(TMR_TCR0_OFFSET);
        hi2 = *tmr_reg(TMR_TCR1_OFFSET);
    } while (hi != hi2);

    return ((uint64_t)hi << 32) | (uint64_t)lo;
}

uint64_t mbv_millis(void)
{
    return mbv_ticks() / (uint64_t)(ZCU102_MBV_SYS_CLK_FREQ / 1000U);
}

void mbv_delay_us(uint32_t us)
{
    uint64_t start = mbv_ticks();
    uint64_t ticks = ((uint64_t)us * (uint64_t)ZCU102_MBV_SYS_CLK_FREQ)
                     / 1000000U;

    while ((mbv_ticks() - start) < ticks) {
        /* busy wait */
    }
}

void mbv_delay_ms(uint32_t ms)
{
    uint64_t start = mbv_ticks();
    uint64_t ticks = ((uint64_t)ms * (uint64_t)ZCU102_MBV_SYS_CLK_FREQ)
                     / 1000U;

    while ((mbv_ticks() - start) < ticks) {
        /* busy wait */
    }
}
