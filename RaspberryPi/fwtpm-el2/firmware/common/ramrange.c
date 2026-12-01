/* ramrange.c
 *
 * Whether a range the payload names (an HVC buffer, the initramfs) is
 * payload RAM: inside one RAM range below 4 GB and clear of BL31 and the
 * monitor. Plain arithmetic, so the host tests can run it.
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
#include "ramrange.h"

int ram_range_ok(const struct fdt_range *ram, int n, uint64_t ipa,
    uint64_t len)
{
    uint64_t end = ipa + len;
    int i;

    if (end < ipa || end > RAM_RANGE_LIMIT)
        return 0;
    if (ipa < PLAT_FW_SIZE)
        return 0;
    if (ipa < PAYLOAD_BASE && end > MONITOR_BASE)
        return 0;
    for (i = 0; i < n; i++) {
        if (ipa >= ram[i].base && end <= ram[i].base + ram[i].size)
            return 1;
    }
    return 0;
}
