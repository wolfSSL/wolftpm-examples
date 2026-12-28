/* PchSmmSpi.h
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
 * Foundation, 51 Franklin Street, Fifth Floor, Boston, MA 02110-1335, USA
 */

#ifndef WOLFTPM_PCH_SMM_SPI_PROTOCOL_H
#define WOLFTPM_PCH_SMM_SPI_PROTOCOL_H

#include <Uefi.h>

/* Intel PCH SPI protocol, revision 1 (flash regions by number), as installed
 * in SMM by the platform SpiSmm driver. Only the members used here are typed;
 * addresses are relative to the start of the region. Write and erase return
 * EFI_ACCESS_DENIED unless every CPU thread is in SMM. */

#define WOLFTPM_PCH_FLASH_REGION_BIOS    1

typedef struct _WOLFTPM_PCH_SMM_SPI_PROTOCOL WOLFTPM_PCH_SMM_SPI_PROTOCOL;

struct _WOLFTPM_PCH_SMM_SPI_PROTOCOL {
    UINT8 Revision;
    EFI_STATUS (EFIAPI *FlashRead)(WOLFTPM_PCH_SMM_SPI_PROTOCOL* spi,
        UINT32 region, UINT32 address, UINT32 size, UINT8* buf);
    EFI_STATUS (EFIAPI *FlashWrite)(WOLFTPM_PCH_SMM_SPI_PROTOCOL* spi,
        UINT32 region, UINT32 address, UINT32 size, UINT8* buf);
    EFI_STATUS (EFIAPI *FlashErase)(WOLFTPM_PCH_SMM_SPI_PROTOCOL* spi,
        UINT32 region, UINT32 address, UINT32 size);
    VOID* FlashReadSfdp;
    VOID* FlashReadJedecId;
    VOID* FlashWriteStatus;
    VOID* FlashReadStatus;
    EFI_STATUS (EFIAPI *GetRegionAddress)(WOLFTPM_PCH_SMM_SPI_PROTOCOL* spi,
        UINT32 region, UINT32* base, UINT32* size);
};

extern EFI_GUID gWolfTpmPchSmmSpiProtocolGuid;

#endif /* WOLFTPM_PCH_SMM_SPI_PROTOCOL_H */
