/* fdt.h
 *
 * Device tree access for the Raspberry Pi EL2 monitor.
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

#ifndef RPI_FDT_H
#define RPI_FDT_H

#include <stdint.h>

#define FDT_E_BAD           (-1)    /* not a usable device tree blob */
#define FDT_E_NOT_COVERED   (-2)

/* 0 when a no-map child of /reserved-memory has a reg entry that contains
 * [base, base + size), otherwise an FDT_E_* value. */
int fdt_reserved_covers(void *fdt, uint64_t base, uint64_t size);

/* Value of property prop of the top-level node named node (for example
 * "chosen"), or NULL. The value stays in the blob, so it can be changed in
 * place as long as its length does not change. */
uint8_t *fdt_find_prop(void *fdt, const char *node, const char *prop,
    uint32_t *len);

/* Value of property prop of the node at path, for example
 * "/axi/pcie@1000110000", or NULL. */
uint8_t *fdt_find_prop_path(void *fdt, const char *path, const char *prop,
    uint32_t *len);

struct fdt_range {
    uint64_t base;
    uint64_t size;
};

/* The reg ranges of the top-level memory nodes, at most max of them.
 * Returns how many, or FDT_E_BAD. */
int fdt_memory_ranges(void *fdt, struct fdt_range *r, int max);

uint32_t fdt_be32(const uint8_t *p);

#endif /* RPI_FDT_H */
