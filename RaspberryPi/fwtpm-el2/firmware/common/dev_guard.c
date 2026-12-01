/* dev_guard.c
 *
 * Hides the registers of SoC devices the device tree disables, from the table
 * in soc/<soc>/dev_table.c. Each of these either masters the bus with physical
 * addresses (DMA engines, GPU, video and display blocks, USB and SD
 * controllers) or feeds the monitor (the RNG200). Linux cannot reach a
 * disabled device through its driver; with its registers unmapped in stage 2
 * it cannot program it by hand either, so a disabled DMA engine cannot be
 * turned on to write the memory the monitor hides. The overlay disables the
 * RNG200 always and the others with its headless, noemmc and nowifi
 * parameters.
 *
 * The decoder, image processor and display sit behind IOMMUs, but Linux
 * programs those, so they do not keep the devices out of hidden memory.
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

#include <stddef.h>
#include <stdint.h>

#include "platform.h"
#include "el2.h"
#include "fdt.h"
#include "dev_guard.h"
#include "uart.h"

/* 1 when the node exists and its status is something other than "okay" */
static int node_disabled(void *fdt, const char *path)
{
    const uint8_t *status;
    uint32_t len = 0;

    if (fdt_find_prop_path(fdt, path, "reg", NULL) == NULL) {
        /* a renamed node would leave its device mapped: say so */
        uart_puts("el2: ");
        uart_puts(path);
        uart_puts(" not in the device tree\n");
        return 0;
    }
    status = fdt_find_prop_path(fdt, path, "status", &len);
    if (status == NULL)
        return 0;
    return !(len >= 2 && status[0] == 'o' && status[1] == 'k');
}

int rpi_dev_guard_init(void *fdt, int *rngHidden)
{
    const struct dev_entry *e;
    unsigned int i;
    int j, all, hidden = 0;

    *rngHidden = 0;
    for (i = 0; i < socDevCount; i++) {
        e = &socDevTable[i];
        all = 1;
        for (j = 0; j < DEV_PATHS && e->paths[j] != NULL; j++)
            all &= node_disabled(fdt, e->paths[j]);
        if (!all)
            continue;
        for (j = 0; j < DEV_RANGES && e->regs[j].size != 0; j++) {
            if (el2_stage2_hide(e->regs[j].base, e->regs[j].size) != 0)
                return -1;
        }
        uart_puts("el2: hidden ");
        uart_puts(e->paths[0]);
        uart_puts("\n");
        if (e->regs[0].base == PLAT_RNG_BASE)
            *rngHidden = 1;
        hidden++;
    }
    return hidden;
}
