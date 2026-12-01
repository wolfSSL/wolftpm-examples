/* nv.h
 *
 * Persistent NV for the fwTPM in the Raspberry Pi EL2 monitor (see nv.c).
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

#ifndef RPI_NV_H
#define RPI_NV_H

#include <stdint.h>

#include <wolftpm/fwtpm/fwtpm_hvc.h>

/* Key sources stored in each image, and the key derivation domain */
#define NV_KEY_TEST         1   /* public test key: no secrecy */
#define NV_KEY_DEVICE       2   /* derived from the OTP device private key */
#define RPI_NV_DOMAIN       "fwtpm-rpi nv"

/* Largest sealed image. */
extern const uint32_t rpiNvExportMax;
/* The journal generation; safe from any core. */
uint64_t rpi_nv_generation(void);
/* Find an image appended to the initramfs, cut it off the initramfs in the
 * device tree and unseal it into the journal, or start a new TPM when there
 * is none. Returns 0, FWTPM_HVC_NV_FRESH or a FWTPM_HVC_NV_E_* error;
 * imageLen is the size found. */
int rpi_nv_load(void *fdt, uint32_t *imageLen);
/* Derive the NV root, lock the firmware keys and load the image; sets
 * fwtpmNvFlags. Returns 0 when the fwTPM may start. Halts when a programmed
 * device key could not be locked away from the payload. */
int rpi_nv_start(void *fdt);
/* After FWTPM_Init: start a new lineage, or stop exporting the NV, when the
 * TPM did not keep the image's seeds. */
struct FWTPM_CTX;
void rpi_nv_bind(const struct FWTPM_CTX *ctx);
void rpi_halt(void) __attribute__((noreturn));

#endif /* RPI_NV_H */
