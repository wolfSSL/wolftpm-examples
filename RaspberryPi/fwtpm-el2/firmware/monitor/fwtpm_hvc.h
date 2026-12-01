/* fwtpm_hvc.h
 *
 * Hypervisor call interface between the EL1 payload and the fwTPM in the
 * Raspberry Pi EL2 monitor. The calls are wolfTPM's
 * (wolftpm/fwtpm/fwtpm_hvc.h); hvc.c is their entry, main.c runs them.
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

#ifndef RPI_FWTPM_HVC_H
#define RPI_FWTPM_HVC_H

#include <wolftpm/fwtpm/fwtpm_hvc.h>

/* main.c: run the command in guestBuf and put the response there. */
int fwtpm_hvc_command(void* guestBuf, unsigned int cmdSz, unsigned int* rspSz);
/* main.c: seal the NV journal into guestBuf. */
int fwtpm_hvc_nv_export(void* guestBuf, unsigned int bufSz,
    unsigned int* imageSz, unsigned long long* generation);
/* main.c: FWTPM_HVC_NV_* flags, set before the payload starts. */
extern unsigned int fwtpmNvFlags;

#endif /* RPI_FWTPM_HVC_H */
