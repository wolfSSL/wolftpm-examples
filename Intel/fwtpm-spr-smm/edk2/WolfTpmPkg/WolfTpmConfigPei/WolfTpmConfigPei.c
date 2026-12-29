/* WolfTpmConfigPei.c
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

/* Selects the SMM-hosted fwTPM as the platform TPM. SMRAM is not available
 * in PEI, so this replaces the TPM probe and signals that PEI TPM setup is
 * done; measurements start in DXE. */

#include <PiPei.h>
#include <Guid/TpmInstance.h>
#include <Library/DebugLib.h>
#include <Library/PcdLib.h>
#include <Library/PeiServicesLib.h>
#include <Ppi/TpmInitialized.h>

extern EFI_GUID gWolfTpmDeviceInstanceGuid;

static const EFI_PEI_PPI_DESCRIPTOR tpmPpis[] = {
    {
        EFI_PEI_PPI_DESCRIPTOR_PPI,
        &gEfiTpmDeviceSelectedGuid,
        NULL
    },
    {
        EFI_PEI_PPI_DESCRIPTOR_PPI | EFI_PEI_PPI_DESCRIPTOR_TERMINATE_LIST,
        &gPeiTpmInitializationDonePpiGuid,
        NULL
    }
};

EFI_STATUS EFIAPI WolfTpmConfigPeiEntryPoint(EFI_PEI_FILE_HANDLE fileHandle,
    const EFI_PEI_SERVICES** peiServices)
{
    EFI_STATUS status;
    UINTN size = sizeof(gWolfTpmDeviceInstanceGuid);

    (void)fileHandle;
    (void)peiServices;

    status = PcdSetPtrS(PcdTpmInstanceGuid, &size,
        &gWolfTpmDeviceInstanceGuid);
    if (EFI_ERROR(status)) {
        DEBUG((DEBUG_ERROR, "WolfTpmConfigPei: TPM not selected: %r\n",
            status));
        return status;
    }
    return PeiServicesInstallPpi(tpmPpis);
}
