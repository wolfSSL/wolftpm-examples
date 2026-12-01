/* dev_table.c (BCM2711)
 *
 * The SoC bus masters (and the RNG200) whose registers the monitor unmaps
 * when the device tree disables them. The two DMA engines, the two camera
 * receivers, and the Wi-Fi SDIO controller with the unused sdhci node each
 * share a page. Only dwc2's own block is listed: its second range is on the
 * mailbox page. The Ethernet MAC, the boot eMMC controller and PCIe are not
 * in the table; they stay with Linux.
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
    { { "/soc/dma-controller@7e007000", "/scb/dma@7e007b00" },
      { { 0xfe007000ULL, 0xf00 } } },
    { { "/v3dbus/v3d@7ec04000" },
      { { 0xfec00000ULL, 0x8000 } } },
    { { "/scb/codec@7eb10000" },
      { { 0xfeb00000ULL, 0x10000 }, { 0xfeb10000ULL, 0x1000 } } },
    { { "/soc/hvs@7e400000" },
      { { 0xfe400000ULL, 0x8000 } } },
    { { "/soc/txp@7e004000" },
      { { 0xfe004000ULL, 0x20 } } },
    { { "/soc/csi@7e800000", "/soc/csi@7e801000" },
      { { 0xfe800000ULL, 0x2008 } } },
    { { "/soc/usb@7e980000" },
      { { 0xfe980000ULL, 0x10000 } } },
    { { "/scb/xhci@7e9c0000" },
      { { 0xfe9c0000ULL, 0x100000 } } },
    { { "/soc/mmcnr@7e300000", "/soc/mmc@7e300000" },
      { { 0xfe300000ULL, 0x100 } } },
    { { "/soc/rng@7e104000" },
      { { PLAT_RNG_BASE, 0x28 } } },
};

const unsigned int socDevCount = sizeof(socDevTable) / sizeof(socDevTable[0]);
