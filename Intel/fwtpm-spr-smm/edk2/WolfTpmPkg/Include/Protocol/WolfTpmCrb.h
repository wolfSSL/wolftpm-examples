/* WolfTpmCrb.h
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

#ifndef WOLFTPM_CRB_PROTOCOL_H
#define WOLFTPM_CRB_PROTOCOL_H

#include <Uefi.h>

/* CRB control area (TCG PC Client Platform TPM Profile, CRB interface) at the
 * start of the region, followed by the shared command/response buffer. With
 * the ACPI start method there are no locality registers: Linux tpm_crb only
 * looks for them 0x40 below the control area. */
#define WOLFTPM_CRB_BUFFER_OFFSET   0x80

/* APM control port: writing the service value raises the SMI */
#define WOLFTPM_APM_CNT_PORT        0xB2

#pragma pack(1)
typedef struct {
    UINT32 Request;            /* 0x00 */
    UINT32 Status;             /* 0x04 */
    UINT32 Cancel;             /* 0x08 */
    UINT32 Start;              /* 0x0C */
    UINT32 InterruptEnable;    /* 0x10 */
    UINT32 InterruptStatus;    /* 0x14 */
    UINT32 CommandSize;        /* 0x18 */
    UINT32 CommandAddressLow;  /* 0x1C */
    UINT32 CommandAddressHigh; /* 0x20 */
    UINT32 ResponseSize;       /* 0x24 */
    UINT64 ResponseAddress;    /* 0x28 */
} WOLFTPM_CRB_CONTROL_AREA;
#pragma pack()

#define WOLFTPM_CRB_START_INVOKE    BIT0
#define WOLFTPM_CRB_STATUS_ERROR    BIT0
#define WOLFTPM_CRB_STATUS_IDLE     BIT1

typedef struct {
    EFI_PHYSICAL_ADDRESS Base; /* Page-aligned start of the CRB area */
    UINT32 Size;               /* Bytes, including the buffer */
    UINT32 BufferSize;         /* Command/response buffer bytes */
    UINT8 SwSmiValue;          /* Written to the APM port to start */
} WOLFTPM_CRB_PROTOCOL;

extern EFI_GUID gWolfTpmCrbProtocolGuid;

#endif /* WOLFTPM_CRB_PROTOCOL_H */
