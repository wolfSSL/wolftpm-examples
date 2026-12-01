/* dev_guard.h
 *
 * Hiding the registers of disabled SoC devices (see dev_guard.c).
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

#ifndef RPI_DEV_GUARD_H
#define RPI_DEV_GUARD_H

#include <stdint.h>

#define DEV_PATHS   2
#define DEV_RANGES  3

struct dev_range {
    uint64_t base;
    uint64_t size;
};

/* A page is hidden only when every node on it is disabled. */
struct dev_entry {
    const char *paths[DEV_PATHS];
    struct dev_range regs[DEV_RANGES];
};

/* Provided by soc/<soc>/dev_table.c */
extern const struct dev_entry socDevTable[];
extern const unsigned int socDevCount;

/* Unmap in stage 2 the registers of every listed SoC device the device tree
 * disables; *rngHidden tells whether the RNG200 was among them. Returns the
 * number of devices hidden, or -1 when the stage-2 tables ran out. Boot
 * core, before the payload starts. */
int rpi_dev_guard_init(void *fdt, int *rngHidden);

#endif /* RPI_DEV_GUARD_H */
