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

/* Sealed image layout (see nv.c) */
#define NV_HDR_SIZE         80
#define NV_TAIL_SIZE        16
#define NV_AAD_SIZE         48
#define NV_LINEAGE          32
#define NV_LINEAGE_SIZE     8
#define NV_SEEDCHK          40
#define NV_SEEDCHK_SIZE     8
#define NV_NONCE            48
#define NV_NONCE_SIZE       12
#define NV_TAG              60
#define NV_TAG_SIZE         16

#define NV_KEY_TEST         1   /* public test key: no secrecy */
#define NV_KEY_DEVICE       2   /* derived from the OTP device private key */

#define NV_FRESH            1   /* no image: the fwTPM starts with new seeds */
#define NV_E_FORMAT         (-20)
#define NV_E_KEY_SOURCE     (-21)
#define NV_E_AUTH           (-22)
#define NV_E_SIZE           (-23)
#define NV_E_RNG            (-24)

/* Incremented by every journal change, read by the HVC path on any core:
 * access with __atomic builtins. */
extern uint64_t rpiNvGeneration;
/* Largest sealed image. */
extern const uint32_t rpiNvExportMax;

struct FWTPM_NV_HAL_S;
struct FWTPM_CTX;

/* Derive the sealing and journal keys from a 32-byte root secret. */
int rpi_nv_set_root(const uint8_t root[32], uint32_t source);
/* Fill in a HAL for FWTPM_NV_SetHAL. */
void rpi_nv_hal(struct FWTPM_NV_HAL_S *hal);
/* Find an image appended to the initramfs, cut it off the initramfs in the
 * device tree and unseal it into the journal. Returns 0, NV_FRESH or an
 * NV_E_* error; imageLen is the size found. */
int rpi_nv_load(void *fdt, uint32_t *imageLen);
/* After FWTPM_Init: check the seeds the TPM ended up with against the loaded
 * image. Returns 1 when they differ (a new lineage was started), 0 when they
 * match or the TPM is new, or a negative error. Every later export records
 * the seeds ctx holds at that moment. */
int rpi_nv_bind_seeds(const struct FWTPM_CTX *ctx);
/* Seal the journal into out. */
int rpi_nv_export(uint8_t *out, uint32_t outMax, uint32_t *outSz,
    uint64_t *seq);

#endif /* RPI_NV_H */
