/* timer.h
 *
 * Time base from the ARM generic timer.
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

#ifndef RPI_TIMER_H
#define RPI_TIMER_H

#include <stdint.h>

uint64_t rpi_ticks(void);
uint64_t rpi_tick_hz(void);
uint64_t rpi_micros(void);
uint64_t rpi_millis(void);
void rpi_delay_ms(unsigned int ms);

#endif /* RPI_TIMER_H */
