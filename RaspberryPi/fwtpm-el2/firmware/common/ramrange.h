/* ramrange.h
 *
 * Payload RAM range check for the Raspberry Pi EL2 monitor (see ramrange.c).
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

#ifndef RPI_RAMRANGE_H
#define RPI_RAMRANGE_H

#include <stdint.h>

#include "fdt.h"

/* The monitor maps and accepts payload buffers only below 4 GB. */
#define RAM_RANGE_LIMIT     (1ULL << 32)

/* 1 when [ipa, ipa + len) lies in one of the n RAM ranges, below 4 GB, and
 * does not touch BL31 or the monitor. */
int ram_range_ok(const struct fdt_range *ram, int n, uint64_t ipa,
    uint64_t len);

#endif /* RPI_RAMRANGE_H */
