/* fwtpm_hvc.h
 *
 * Hypervisor call interface between the EL1 payload and the fwTPM in the
 * Raspberry Pi EL2 monitor. SMCCC fast calls in the vendor specific hypervisor
 * service range; linux/tpm_fwtpm_hvc.c carries the same numbers.
 *
 * FWTPM_HVC_INFO
 *   out: x0 = 0, x1 = FWTPM_HVC_MAGIC, x2 = interface version,
 *        x3 = largest command and response size in bytes
 * FWTPM_HVC_COMMAND
 *   in:  x1 = physical address of a buffer of FWTPM_HVC_BUF_SIZE bytes, 4 KB
 *             aligned, in one RAM range of the device tree below 4 GB; it
 *             holds the command
 *        x2 = command size in bytes
 *   out: x0 = 0 with the response in the buffer and x1 = response size,
 *        x0 = FWTPM_HVC_PREEMPTED, or a negative FWTPM_HVC_E_* value;
 *        x2 = NV generation, which changes whenever the NV journal does
 *        (in every result, errors included)
 * FWTPM_HVC_RESUME
 *   Continue a command that returned FWTPM_HVC_PREEMPTED. Same results as
 *   FWTPM_HVC_COMMAND.
 * FWTPM_HVC_NV_INFO (version 2)
 *   out: x0 = 0, x1 = FWTPM_HVC_NV_* flags,
 *        x2 = largest sealed NV image in bytes, 0 without persistent NV
 * FWTPM_HVC_NV_EXPORT (version 2)
 *   in:  x1 = physical address of a buffer, 4 KB aligned, in one RAM range
 *             below 4 GB
 *        x2 = buffer size in bytes
 *   out: x0 = 0 with the sealed NV image in the buffer, x1 = image size,
 *        x2 = NV generation it holds; FWTPM_HVC_E_INVALID with x1 = the size
 *        needed when the buffer is too small; can also be preempted. On an
 *        error x2 is the current NV generation.
 *   The payload stores the image where the firmware loads it at the next
 *   boot. It is encrypted and authenticated by the monitor.
 *
 * A command is preempted when an interrupt for the caller's CPU arrives while
 * it runs: the monitor parks it and returns so the interrupt can be taken.
 * This only happens when the caller has interrupts enabled; a call made with
 * interrupts masked runs to completion.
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

#define FWTPM_HVC_INFO          0xC6005400U
#define FWTPM_HVC_COMMAND       0xC6005401U
#define FWTPM_HVC_RESUME        0xC6005402U
#define FWTPM_HVC_NV_EXPORT     0xC6005403U
#define FWTPM_HVC_NV_INFO       0xC6005404U

#define FWTPM_HVC_MAGIC         0x4D505457U /* "WTPM" */
#define FWTPM_HVC_VERSION       2
#define FWTPM_HVC_BUF_SIZE      8192

#define FWTPM_HVC_PREEMPTED          1
#define FWTPM_HVC_E_NOT_SUPPORTED   (-1) /* SMCCC unknown function */
#define FWTPM_HVC_E_INVALID         (-2)
#define FWTPM_HVC_E_BUSY            (-3) /* another command is in progress */
#define FWTPM_HVC_E_FAILURE         (-4)

#define FWTPM_HVC_NV_PERSISTENT     0x1U /* NV survives a reboot */
#define FWTPM_HVC_NV_DEVICE_KEY     0x2U /* sealed with the OTP device key */

/* main.c: run the command in guestBuf and put the response there. */
int fwtpm_hvc_command(void* guestBuf, unsigned int cmdSz, unsigned int* rspSz);
/* main.c: seal the NV journal into guestBuf. */
int fwtpm_hvc_nv_export(void* guestBuf, unsigned int bufSz,
    unsigned int* imageSz, unsigned long long* generation);
/* main.c: FWTPM_HVC_NV_* flags, set before the payload starts. */
extern unsigned int fwtpmNvFlags;

#endif /* RPI_FWTPM_HVC_H */
