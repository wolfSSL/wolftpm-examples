/* mbox.h
 *
 * VPU firmware mailbox property interface (channel 8), polled.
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

#ifndef RPI_MBOX_H
#define RPI_MBOX_H

/* bus address = physical address + alias, for RAM the VPU can reach */
#ifndef PLAT_MBOX_BUS_ALIAS
#define PLAT_MBOX_BUS_ALIAS     0U
#endif

#include <stdint.h>

#define MBOX_RESPONSE_OK    0x80000000U /* message word 1 after success */
#define MBOX_TAG_RESPONSE   0x80000000U /* set in a tag's size word */

#define MBOX_E_ARG          (-1)
#define MBOX_E_TIMEOUT      (-2)
#define MBOX_E_FIRMWARE     (-3)

/* Send one property message and wait for the reply, which the firmware
 * writes over msg. msg holds the size in bytes in word 0, 0 in word 1, the
 * tags and a 0 end tag; it must be 16-byte aligned and below 4 GB. */
int rpi_mbox_property(void *msg, uint32_t size);

#endif /* RPI_MBOX_H */
