/* nv.c
 *
 * Persistent NV for the fwTPM in the Raspberry Pi EL2 monitor. The journal
 * and its sealed image are wolfTPM's (src/fwtpm/ports/hvc/fwtpm_hvc_nv.c);
 * this finds the image the Pi firmware loads appended to the initramfs
 * (listed after it in config.txt) and cuts it off the initramfs, which the
 * kernel rejects with anything appended.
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

#include <wolftpm/tpm2_types.h>
#include <wolftpm/fwtpm/fwtpm_hvc.h>

#include <stdint.h>

#include "platform.h"
#include "el2.h"
#include "fdt.h"
#include "nv.h"

const uint32_t rpiNvExportMax = FWTPM_HVC_NV_EXPORT_MAX;

uint64_t rpi_nv_generation(void)
{
    return FWTPM_HVC_NvGeneration();
}

static uint64_t prop_get(const uint8_t *p, uint32_t len)
{
    return (len == 8) ? (((uint64_t)fdt_be32(p) << 32) | fdt_be32(p + 4)) :
        fdt_be32(p);
}

static void prop_set(uint8_t *p, uint32_t len, uint64_t v)
{
    uint32_t i;

    for (i = 0; i < len; i++)
        p[i] = (uint8_t)(v >> (8 * (len - 1 - i)));
    el2_dcache_clean(p, len, 0);
}

int rpi_nv_load(void *fdt, uint32_t *imageLen)
{
    uint8_t *startProp, *endProp;
    uint32_t startLen, endLen, imgLen = 0;
    uint64_t start, end;
    int rc;

    *imageLen = 0;
    startProp = fdt_find_prop(fdt, "chosen", "linux,initrd-start", &startLen);
    endProp = fdt_find_prop(fdt, "chosen", "linux,initrd-end", &endLen);
    if (startProp == NULL || endProp == NULL ||
            (startLen != 4 && startLen != 8) || (endLen != 4 && endLen != 8))
        return FWTPM_HVC_NvLoad(NULL, 0);
    start = prop_get(startProp, startLen);
    end = prop_get(endProp, endLen);
    if (end < start || end - start > UINT32_MAX ||
            !el2_guest_range_ok(start, end - start))
        return FWTPM_HVC_NvLoad(NULL, 0);

    rc = FWTPM_HVC_NvLocate((const byte *)(uintptr_t)start,
        (word32)(end - start), &imgLen);
    if (rc == FWTPM_HVC_NV_FRESH)
        return FWTPM_HVC_NvLoad(NULL, 0);
    if (rc != 0)
        return rc;
    /* cut off whatever its content */
    prop_set(endProp, endLen, end - imgLen);
    *imageLen = imgLen;
    return FWTPM_HVC_NvLoad((const byte *)(uintptr_t)(end - imgLen), imgLen);
}
