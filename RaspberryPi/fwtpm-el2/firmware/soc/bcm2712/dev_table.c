/* dev_table.c (BCM2712)
 *
 * The SoC bus masters (and the RNG200) whose registers the monitor unmaps
 * when the device tree disables them. The two DMA engines share one page.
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
#include "dev_guard.h"

const struct dev_entry socDevTable[] = {
    { { "/axi/dma@10000", "/axi/dma@10600" },
      { { 0x1000010000ULL, 0xc00 } } },
    { { "/axi/v3d@2000000" },
      { { 0x1002000000ULL, 0x4000 }, { 0x1002008000ULL, 0x6000 },
        { 0x1002030800ULL, 0x700 } } },
    { { "/axi/codec@800000" },
      { { 0x1000800000ULL, 0x10000 }, { 0x1000840000ULL, 0x1000 } } },
    { { "/axi/pisp_be@880000" },
      { { 0x1000880000ULL, 0x4000 } } },
    { { "/axi/usb@480000" },
      { { 0x1000480000ULL, 0x10000 } } },
    { { "/hvs@107c580000" },
      { { 0x107c580000ULL, 0x1a000 } } },
    { { "/soc@107c000000/mmc@fff000" },
      { { 0x1000fff000ULL, 0x600 } } },
    { { "/axi/mmc@1100000" },
      { { 0x1001100000ULL, 0x600 } } },
    { { "/soc@107c000000/rng@7d208000" },
      { { PLAT_RNG_BASE, 0x28 } } },
};

const unsigned int socDevCount = sizeof(socDevTable) / sizeof(socDevTable[0]);
