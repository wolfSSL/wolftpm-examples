/* Tpm2InstanceLibWolfSmm.c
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

/* Tpm2DeviceLibRouter instance for the SMM-hosted wolfTPM fwTPM. Firmware
 * submits a command the same way the OS does: through the CRB buffer and a
 * write of the service value to the APM control port. */

#include <Uefi.h>
#include <Guid/TpmInstance.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/Tpm2DeviceLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/WolfTpmCrb.h>

#define TPM_HDR_SIZE            10
#define TPM_HDR_SIZE_OFFSET     2

static WOLFTPM_CRB_PROTOCOL* crbProtocol;

static EFI_STATUS EFIAPI WolfSmmSubmitCommand(UINT32 cmdSz, UINT8* cmd,
    UINT32* rspSz, UINT8* rsp)
{
    volatile WOLFTPM_CRB_CONTROL_AREA* ctrl;
    UINT8* buffer;
    UINT32 size;

    if (crbProtocol == NULL || cmdSz < TPM_HDR_SIZE ||
            cmdSz > crbProtocol->BufferSize) {
        return EFI_DEVICE_ERROR;
    }
    /* The SMI handler takes the size from the header: a larger one would run
     * bytes of an earlier response */
    if (SwapBytes32(ReadUnaligned32(
            (UINT32*)(cmd + TPM_HDR_SIZE_OFFSET))) != cmdSz) {
        return EFI_INVALID_PARAMETER;
    }
    ctrl = (WOLFTPM_CRB_CONTROL_AREA*)(UINTN)crbProtocol->Base;
    buffer = (UINT8*)(UINTN)(crbProtocol->Base + WOLFTPM_CRB_BUFFER_OFFSET);

    CopyMem(buffer, cmd, cmdSz);
    ctrl->Status &= ~(UINT32)WOLFTPM_CRB_STATUS_ERROR;
    ctrl->Start = WOLFTPM_CRB_START_INVOKE;
    IoWrite8(WOLFTPM_APM_CNT_PORT, crbProtocol->SwSmiValue);

    if ((ctrl->Start & WOLFTPM_CRB_START_INVOKE) != 0 ||
            (ctrl->Status & WOLFTPM_CRB_STATUS_ERROR) != 0) {
        return EFI_DEVICE_ERROR;
    }

    size = SwapBytes32(ReadUnaligned32(
        (UINT32*)(buffer + TPM_HDR_SIZE_OFFSET)));
    if (size < TPM_HDR_SIZE || size > crbProtocol->BufferSize) {
        return EFI_DEVICE_ERROR;
    }
    if (size > *rspSz) {
        *rspSz = size;
        return EFI_BUFFER_TOO_SMALL;
    }
    CopyMem(rsp, buffer, size);
    *rspSz = size;
    return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI WolfSmmRequestUseTpm(void)
{
    return (crbProtocol != NULL) ? EFI_SUCCESS : EFI_NOT_FOUND;
}

/* The GUID is gWolfTpmDeviceInstanceGuid */
static TPM2_DEVICE_INTERFACE tpm2Device = {
    { 0x712bae03, 0xb061, 0x4402,
        { 0xae, 0x0a, 0x16, 0x01, 0x00, 0xec, 0x06, 0xe8 } },
    WolfSmmSubmitCommand,
    WolfSmmRequestUseTpm
};

EFI_STATUS EFIAPI Tpm2InstanceLibWolfSmmConstructor(EFI_HANDLE imageHandle,
    EFI_SYSTEM_TABLE* systemTable)
{
    EFI_STATUS status;

    (void)imageHandle;
    (void)systemTable;

    status = gBS->LocateProtocol(&gWolfTpmCrbProtocolGuid, NULL,
        (VOID**)&crbProtocol);
    if (EFI_ERROR(status)) {
        crbProtocol = NULL;
        return EFI_SUCCESS;
    }

    /* EFI_UNSUPPORTED: another TPM is selected */
    status = Tpm2RegisterTpm2DeviceLib(&tpm2Device);
    if (status == EFI_UNSUPPORTED) {
        status = EFI_SUCCESS;
    }
    return status;
}
