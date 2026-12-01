/* timer.c
 *
 * Time base from the ARM generic timer (physical counter, 54 MHz on the
 * BCM2711 and BCM2712). The counter runs from reset, so the values are time
 * since boot.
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
#include "timer.h"

uint64_t rpi_ticks(void)
{
    uint64_t v;

    __asm__ volatile("isb; mrs %0, cntpct_el0" : "=r"(v));
    return v;
}

uint64_t rpi_tick_hz(void)
{
    uint64_t v;

    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(v));
    return (v != 0) ? v : PLAT_TIMER_HZ;
}

uint64_t rpi_micros(void)
{
    uint64_t hz = rpi_tick_hz();
    uint64_t t = rpi_ticks();

    return (t / hz) * 1000000ULL + ((t % hz) * 1000000ULL) / hz;
}

uint64_t rpi_millis(void)
{
    return rpi_micros() / 1000ULL;
}

void rpi_delay_ms(unsigned int ms)
{
    uint64_t end = rpi_micros() + (uint64_t)ms * 1000ULL;

    while (rpi_micros() < end)
        ;
}
