/* WolfTpmSmm.c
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

/* wolfTPM fwTPM hosted in System Management Mode.
 *
 * The TPM is exposed through a TCG CRB control area and buffer in reserved
 * memory. A requester (the OS tpm_crb driver through the ACPI _DSM start
 * method, or firmware) fills the buffer, sets CRB Start and writes the
 * service value to the APM control port. The SMI handler copies the command
 * into SMRAM, runs it through the fwTPM and writes the response back. The
 * buffer location is fixed here; the address fields in the control area are
 * never trusted. */

#include <PiSmm.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PcdLib.h>
#include <Library/SmmServicesTableLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/SmmSwDispatch2.h>
#include <Protocol/PchSmmSpi.h>
#include <Protocol/WolfTpmCrb.h>

#include <user_settings.h>
#include <wolftpm/fwtpm/fwtpm.h>
#include <wolftpm/fwtpm/fwtpm_command.h>
#include <wolftpm/fwtpm/fwtpm_nv.h>
#include <wolfssl/wolfcrypt/sha256.h>
#ifdef WOLFTPM_SMM_FIPS_READY
#include <wolfssl/wolfcrypt/fips_test.h>
#endif

#define SMM_NV_RAM_SIZE         (64 * 1024)
#define SMM_NV_VERIFY_CHUNK     256

#define TPM_HDR_SIZE            10
#define TPM_HDR_SIZE_OFFSET     2
#define TPM_HDR_CODE_OFFSET     6

#define MSR_PPIN_CTL            0x4E
#define MSR_PPIN_CTL_LOCK       BIT0
#define MSR_PPIN_CTL_ENABLE     BIT1
#define MSR_PPIN                0x4F
#define MSR_PLATFORM_INFO       0xCE
#define MSR_PLATFORM_INFO_PPIN  BIT23

static FWTPM_CTX fwCtx;
static byte* fwCmdBuf;
static byte* fwRspBuf;
static int fwStarted;
static int fwReady;

static byte nvRam[SMM_NV_RAM_SIZE];
static byte nvKey[WC_SHA256_DIGEST_SIZE];
static WOLFTPM_PCH_SMM_SPI_PROTOCOL* nvSpi;
static UINT32 nvBase;
static UINT32 nvSize;

static WOLFTPM_CRB_PROTOCOL* crbProtocol;
static EFI_HANDLE crbHandle;
static volatile WOLFTPM_CRB_CONTROL_AREA* crbCtrl;
static byte* crbBuffer;

static UINT8 swSmiValue;
static EFI_HANDLE rootSmiHandle;
static int swSmiFailed;

/* NV HAL: a journal in SPI flash, or SMRAM when the build names no flash area
 * (TPM state then lasts until reset) */
static int SmmNvRead(void* ctx, word32 offset, byte* buf, word32 size)
{
    EFI_STATUS status;

    (void)ctx;

    if (offset > nvSize || size > nvSize - offset) {
        return BAD_FUNC_ARG;
    }
    if (nvSpi == NULL) {
        XMEMCPY(buf, nvRam + offset, size);
        return TPM_RC_SUCCESS;
    }
    status = nvSpi->FlashRead(nvSpi, WOLFTPM_PCH_FLASH_REGION_BIOS,
        nvBase + offset, size, buf);
    return EFI_ERROR(status) ? TPM_RC_FAILURE : TPM_RC_SUCCESS;
}

static int SmmNvWrite(void* ctx, word32 offset, const byte* buf, word32 size)
{
    EFI_STATUS status;
    byte check[SMM_NV_VERIFY_CHUNK];
    word32 pos;
    word32 len;

    if (offset > nvSize || size > nvSize - offset) {
        return BAD_FUNC_ARG;
    }
    if (nvSpi == NULL) {
        XMEMCPY(nvRam + offset, buf, size);
        return TPM_RC_SUCCESS;
    }
    status = nvSpi->FlashWrite(nvSpi, WOLFTPM_PCH_FLASH_REGION_BIOS,
        nvBase + offset, size, (UINT8*)buf);
    if (EFI_ERROR(status)) {
        return TPM_RC_FAILURE;
    }
    /* The journal treats a successful write as durable: read it back */
    for (pos = 0; pos < size; pos += len) {
        len = size - pos;
        if (len > sizeof(check)) {
            len = sizeof(check);
        }
        if (SmmNvRead(ctx, offset + pos, check, len) != TPM_RC_SUCCESS ||
                XMEMCMP(check, buf + pos, len) != 0) {
            DEBUG((DEBUG_ERROR,
                "WolfTpmSmm: flash write did not verify at 0x%x\n",
                nvBase + offset + pos));
            return TPM_RC_FAILURE;
        }
    }
    return TPM_RC_SUCCESS;
}

static int SmmNvErase(void* ctx, word32 offset, word32 size)
{
    EFI_STATUS status;

    (void)ctx;

    if (offset > nvSize || size > nvSize - offset) {
        return BAD_FUNC_ARG;
    }
    if (nvSpi == NULL) {
        XMEMSET(nvRam + offset, 0xFF, size);
        return TPM_RC_SUCCESS;
    }
    status = nvSpi->FlashErase(nvSpi, WOLFTPM_PCH_FLASH_REGION_BIOS,
        nvBase + offset, size);
    return EFI_ERROR(status) ? TPM_RC_FAILURE : TPM_RC_SUCCESS;
}

static int SmmNvGetKey(void* ctx, byte* key, word32* keySz)
{
    (void)ctx;

    if (*keySz < sizeof(nvKey)) {
        return BUFFER_E;
    }
    XMEMCPY(key, nvKey, sizeof(nvKey));
    *keySz = sizeof(nvKey);
    return TPM_RC_SUCCESS;
}

/* Journal MAC key: SHA-256 of a label and the CPU's PPIN, so the stored state
 * belongs to this CPU. The PPIN is not secret: this detects corruption and a
 * journal written on another CPU, not tampering. Read once, because the
 * platform may lock the PPIN before the OS starts. */
static int SmmNvInitKey(void)
{
    const char* label = (const char*)PcdGetPtr(PcdWolfTpmNvKeyLabel);
    wc_Sha256 sha;
    UINT64 ctl;
    UINT64 ppin;
    int rc;

    if ((AsmReadMsr64(MSR_PLATFORM_INFO) & MSR_PLATFORM_INFO_PPIN) == 0) {
        return NOT_COMPILED_IN;
    }
    ctl = AsmReadMsr64(MSR_PPIN_CTL);
    if ((ctl & MSR_PPIN_CTL_ENABLE) != 0) {
        ppin = AsmReadMsr64(MSR_PPIN);
    }
    else if ((ctl & MSR_PPIN_CTL_LOCK) != 0) {
        return NOT_COMPILED_IN;
    }
    else {
        AsmWriteMsr64(MSR_PPIN_CTL, ctl | MSR_PPIN_CTL_ENABLE);
        ppin = AsmReadMsr64(MSR_PPIN);
        AsmWriteMsr64(MSR_PPIN_CTL, ctl);
    }
    if (ppin == 0) {
        return NOT_COMPILED_IN;
    }

    rc = wc_InitSha256(&sha);
    if (rc == 0) {
        rc = wc_Sha256Update(&sha, (const byte*)label, (word32)XSTRLEN(label));
        if (rc == 0) {
            rc = wc_Sha256Update(&sha, (const byte*)&ppin, sizeof(ppin));
        }
        if (rc == 0) {
            rc = wc_Sha256Final(&sha, nvKey);
        }
        wc_Sha256Free(&sha);
    }
    return rc;
}

/* Fill in the NV HAL. The flash area has to be reserved for the TPM.
 * FWTPM_Init refuses one with other data, except up to 32 bytes at the start
 * of an erased half, which it takes for a journal header cut by a power loss.
 */
static int SmmNvInit(FWTPM_NV_HAL* hal)
{
    EFI_STATUS status;
    UINT32 address = PcdGet32(PcdWolfTpmNvFlashAddress);
    UINT32 size = PcdGet32(PcdWolfTpmNvFlashSize);
    UINT32 regionBase;
    UINT32 regionSize;

    XMEMSET(hal, 0, sizeof(*hal));
    hal->read = SmmNvRead;
    hal->write = SmmNvWrite;
    hal->erase = SmmNvErase;
    hal->writeAlign = 1;

    if (size == 0) {
        nvSize = sizeof(nvRam);
        hal->maxSize = nvSize;
        return SmmNvErase(NULL, 0, nvSize);
    }

    /* Each half is one journal region and has to be erasable on its own */
    if (size > FWTPM_NV_MAX_SIZE || (address & (SIZE_4KB - 1)) != 0 ||
            (size & (SIZE_8KB - 1)) != 0) {
        DEBUG((DEBUG_ERROR, "WolfTpmSmm: bad flash area 0x%x size 0x%x\n",
            address, size));
        return BAD_FUNC_ARG;
    }
    status = nvSpi->GetRegionAddress(nvSpi, WOLFTPM_PCH_FLASH_REGION_BIOS,
        &regionBase, &regionSize);
    if (EFI_ERROR(status) || address < regionBase || size > regionSize ||
            address - regionBase > regionSize - size) {
        DEBUG((DEBUG_ERROR,
            "WolfTpmSmm: flash area 0x%x is not in the BIOS region (%r)\n",
            address, status));
        return BAD_FUNC_ARG;
    }
    nvBase = address - regionBase;
    nvSize = size;

    hal->maxSize = nvSize;
    hal->appendOnly = 1;
    hal->twoRegions = 1;
    hal->get_integrity_key = SmmNvGetKey;
    return SmmNvInitKey();
}

/* The platform TimerLib has to count in 64 bits: a narrower counter wraps
 * while the TPM is idle */
static UINT64 SmmClockGetMs(void* ctx)
{
    (void)ctx;

    return DivU64x32(GetTimeInNanoSecond(GetPerformanceCounter()), 1000000);
}

#ifdef WOLFTPM_SMM_FIPS_READY
/* The in-core integrity check fails in a build with another
 * WOLFCRYPT_FIPS_CORE_HASH_VALUE; print the hash it needs */
static int SmmFipsStart(void)
{
    int status;

    fipsEntry();
    status = wolfCrypt_GetStatus_fips();
    if (status == 0) {
        DEBUG((DEBUG_INFO, "WolfTpmSmm: %a, FIPS status 0\n",
            wolfCrypt_GetVersion_fips()));
    }
    else {
        DEBUG((DEBUG_ERROR, "WolfTpmSmm: FIPS status %d, in-core hash %a\n",
            status, wolfCrypt_GetRawComputedHash_fips()));
    }
    return status;
}
#endif

static UINT32 SmmGetU32(const byte* buf)
{
    return SwapBytes32(ReadUnaligned32((const UINT32*)buf));
}

/* TPM2_Startup(CLEAR): there is no PEI phase TPM to have done it */
static int SmmTpmStartup(void)
{
    static const byte startupClear[] = {
        0x80, 0x01,                 /* TPM_ST_NO_SESSIONS */
        0x00, 0x00, 0x00, 0x0C,     /* size */
        0x00, 0x00, 0x01, 0x44,     /* TPM_CC_Startup */
        0x00, 0x00                  /* TPM_SU_CLEAR */
    };
    int rspSz = FWTPM_MAX_COMMAND_SIZE;
    int rc;

    rc = FWTPM_ProcessCommand(&fwCtx, startupClear, (int)sizeof(startupClear),
        fwRspBuf, &rspSz, 0);
    if (rc == TPM_RC_SUCCESS) {
        rc = (rspSz < TPM_HDR_SIZE) ? TPM_RC_FAILURE :
            (int)SmmGetU32(fwRspBuf + TPM_HDR_CODE_OFFSET);
    }
    return rc;
}

/* Announce the TPM to WolfTpmAcpi and to firmware. Only a TPM that started is
 * announced: Tcg2Dxe stops the boot of a debug build when one returns errors */
static void SmmPublish(void)
{
    EFI_STATUS status;

    if (!fwReady || swSmiFailed || crbHandle != NULL) {
        return;
    }
    status = gBS->InstallProtocolInterface(&crbHandle,
        &gWolfTpmCrbProtocolGuid, EFI_NATIVE_INTERFACE, crbProtocol);
    if (EFI_ERROR(status)) {
        DEBUG((DEBUG_ERROR, "WolfTpmSmm: CRB protocol not installed (%r)\n",
            status));
    }
}

/* Start the fwTPM once: at entry, or when the SPI protocol is installed.
 * Without the flash journal the build names there is no TPM, since keys made
 * in SMRAM instead would be lost at reset. */
static void SmmTpmStart(void)
{
    FWTPM_NV_HAL nvHal;
    int rc;

    if (fwStarted) {
        return;
    }
    if (PcdGet32(PcdWolfTpmNvFlashSize) != 0 &&
            EFI_ERROR(gSmst->SmmLocateProtocol(&gWolfTpmPchSmmSpiProtocolGuid,
                NULL, (VOID**)&nvSpi))) {
        DEBUG((DEBUG_INFO, "WolfTpmSmm: no TPM until the SPI protocol is "
            "installed\n"));
        return;
    }
    fwStarted = 1;

#ifdef WOLFTPM_SMM_FIPS_READY
    if (SmmFipsStart() != 0) {
        return;
    }
#endif

    rc = SmmNvInit(&nvHal);
    if (rc == TPM_RC_SUCCESS) {
        rc = FWTPM_NV_SetHAL(&fwCtx, &nvHal);
    }
    if (rc == TPM_RC_SUCCESS) {
        rc = FWTPM_Clock_SetHAL(&fwCtx, SmmClockGetMs, NULL);
    }
    if (rc == TPM_RC_SUCCESS) {
        rc = FWTPM_Init(&fwCtx);
    }
    if (rc == TPM_RC_SUCCESS) {
        rc = SmmTpmStartup();
    }
    if (rc != TPM_RC_SUCCESS) {
        DEBUG((DEBUG_ERROR, "WolfTpmSmm: fwTPM start failed %d, no TPM\n",
            rc));
        return;
    }
    fwReady = 1;
    DEBUG((DEBUG_INFO, "WolfTpmSmm: fwTPM started, state in %a, %u bytes\n",
        (nvSpi != NULL) ? "SPI flash" : "SMRAM", nvSize));
    SmmPublish();
}

static EFI_STATUS EFIAPI SmmSpiNotify(const EFI_GUID* protocol,
    VOID* interface, EFI_HANDLE handle)
{
    (void)protocol;
    (void)interface;
    (void)handle;

    SmmTpmStart();
    return EFI_SUCCESS;
}

static void SmmCrbProcess(void)
{
    UINT32 cmdSz;
    UINT32 used = 0;
    int rspSz = FWTPM_MAX_COMMAND_SIZE;
    int rc;

    XMEMCPY(fwCmdBuf, crbBuffer, TPM_HDR_SIZE);
    cmdSz = SmmGetU32(fwCmdBuf + TPM_HDR_SIZE_OFFSET);
    if (!fwReady || cmdSz < TPM_HDR_SIZE || cmdSz > FWTPM_MAX_COMMAND_SIZE) {
        crbCtrl->Status |= WOLFTPM_CRB_STATUS_ERROR;
        crbCtrl->Start = 0;
        return;
    }

    /* Run a copy in SMRAM, with the header that was checked above, so the
     * command cannot change while it is processed */
    XMEMCPY(fwCmdBuf + TPM_HDR_SIZE, crbBuffer + TPM_HDR_SIZE,
        cmdSz - TPM_HDR_SIZE);
    rc = FWTPM_ProcessCommand(&fwCtx, fwCmdBuf, (int)cmdSz, fwRspBuf, &rspSz,
        0);
    if (rc == TPM_RC_SUCCESS && rspSz >= TPM_HDR_SIZE &&
            rspSz <= FWTPM_MAX_COMMAND_SIZE) {
        used = (UINT32)rspSz;
        XMEMCPY(crbBuffer, fwRspBuf, used);
        crbCtrl->Status &= ~(UINT32)WOLFTPM_CRB_STATUS_ERROR;
    }
    else {
        crbCtrl->Status |= WOLFTPM_CRB_STATUS_ERROR;
    }

    /* Commands and responses carry authorization values and secrets */
    if (cmdSz > used) {
        TPM2_ForceZero(crbBuffer + used, cmdSz - used);
    }
    TPM2_ForceZero(fwCmdBuf, cmdSz);
    TPM2_ForceZero(fwRspBuf, FWTPM_MAX_COMMAND_SIZE);

    crbCtrl->Start = 0;
}

/* Root handler, used until the platform's SW SMI dispatcher is available */
static EFI_STATUS EFIAPI SmmRootSmiHandler(EFI_HANDLE dispatchHandle,
    const VOID* context, VOID* commBuffer, UINTN* commBufferSize)
{
    (void)dispatchHandle;
    (void)context;
    (void)commBuffer;
    (void)commBufferSize;

    if (IoRead8(WOLFTPM_APM_CNT_PORT) != swSmiValue ||
            (crbCtrl->Start & WOLFTPM_CRB_START_INVOKE) == 0) {
        return EFI_WARN_INTERRUPT_SOURCE_PENDING;
    }
    SmmCrbProcess();
    return EFI_WARN_INTERRUPT_SOURCE_QUIESCED;
}

static EFI_STATUS EFIAPI SmmSwSmiHandler(EFI_HANDLE dispatchHandle,
    const VOID* context, VOID* commBuffer, UINTN* commBufferSize)
{
    (void)dispatchHandle;
    (void)context;
    (void)commBuffer;
    (void)commBufferSize;

    if ((crbCtrl->Start & WOLFTPM_CRB_START_INVOKE) != 0) {
        SmmCrbProcess();
    }
    return EFI_SUCCESS;
}

/* Claim the SW SMI value through the dispatcher, so that no other driver is
 * given the same one, and drop the root handler. If the dispatcher refuses,
 * the value may be in use or never raise an SMI, so there is no TPM. */
static void SmmRegisterSwSmi(void)
{
    EFI_STATUS status;
    EFI_SMM_SW_DISPATCH2_PROTOCOL* dispatch;
    EFI_SMM_SW_REGISTER_CONTEXT swContext;
    EFI_HANDLE swHandle;

    status = gSmst->SmmLocateProtocol(&gEfiSmmSwDispatch2ProtocolGuid, NULL,
        (VOID**)&dispatch);
    if (EFI_ERROR(status) || rootSmiHandle == NULL) {
        return;
    }

    swContext.SwSmiInputValue = swSmiValue;
    status = dispatch->Register(dispatch, SmmSwSmiHandler, &swContext,
        &swHandle);
    gSmst->SmiHandlerUnRegister(rootSmiHandle);
    rootSmiHandle = NULL;
    if (EFI_ERROR(status)) {
        DEBUG((DEBUG_ERROR, "WolfTpmSmm: SW SMI 0x%x not registered (%r), "
            "no TPM\n", swSmiValue, status));
        swSmiFailed = 1;
        if (crbHandle != NULL) {
            gBS->UninstallProtocolInterface(crbHandle,
                &gWolfTpmCrbProtocolGuid, crbProtocol);
            crbHandle = NULL;
        }
        return;
    }
    DEBUG((DEBUG_INFO,
        "WolfTpmSmm: SW SMI 0x%x registered with the dispatcher\n",
        swSmiValue));
}

static EFI_STATUS EFIAPI SmmSwDispatchNotify(const EFI_GUID* protocol,
    VOID* interface, EFI_HANDLE handle)
{
    (void)protocol;
    (void)interface;
    (void)handle;

    SmmRegisterSwSmi();
    return EFI_SUCCESS;
}

EFI_STATUS EFIAPI WolfTpmSmmEntryPoint(EFI_HANDLE imageHandle,
    EFI_SYSTEM_TABLE* systemTable)
{
    EFI_STATUS status;
    EFI_PHYSICAL_ADDRESS base = BASE_4GB - 1;
    EFI_PHYSICAL_ADDRESS buffer;
    UINTN pages;
    VOID* registration;

    (void)imageHandle;
    (void)systemTable;

    swSmiValue = PcdGet8(PcdWolfTpmSwSmiValue);

    /* Reserved (not RAM) so the OS maps it as the TPM device region */
    pages = EFI_SIZE_TO_PAGES(WOLFTPM_CRB_BUFFER_OFFSET +
        FWTPM_MAX_COMMAND_SIZE);
    status = gBS->AllocatePages(AllocateMaxAddress, EfiReservedMemoryType,
        pages, &base);
    if (EFI_ERROR(status)) {
        return status;
    }
    ZeroMem((VOID*)(UINTN)base, EFI_PAGES_TO_SIZE(pages));

    buffer = base + WOLFTPM_CRB_BUFFER_OFFSET;
    crbBuffer = (byte*)(UINTN)buffer;
    crbCtrl = (WOLFTPM_CRB_CONTROL_AREA*)(UINTN)base;
    crbCtrl->Status = WOLFTPM_CRB_STATUS_IDLE;
    crbCtrl->CommandSize = FWTPM_MAX_COMMAND_SIZE;
    crbCtrl->CommandAddressLow = (UINT32)buffer;
    crbCtrl->CommandAddressHigh = (UINT32)RShiftU64(buffer, 32);
    crbCtrl->ResponseSize = FWTPM_MAX_COMMAND_SIZE;
    crbCtrl->ResponseAddress = buffer;

    fwCmdBuf = AllocateZeroPool(FWTPM_MAX_COMMAND_SIZE);
    fwRspBuf = AllocateZeroPool(FWTPM_MAX_COMMAND_SIZE);
    /* The protocol lives in boot services memory for the DXE consumers */
    status = gBS->AllocatePool(EfiBootServicesData, sizeof(*crbProtocol),
        (VOID**)&crbProtocol);
    if (fwCmdBuf == NULL || fwRspBuf == NULL) {
        status = EFI_OUT_OF_RESOURCES;
    }
    if (!EFI_ERROR(status)) {
        crbProtocol->Base = base;
        crbProtocol->Size = (UINT32)EFI_PAGES_TO_SIZE(pages);
        crbProtocol->BufferSize = FWTPM_MAX_COMMAND_SIZE;
        crbProtocol->SwSmiValue = swSmiValue;
        status = gSmst->SmiHandlerRegister(SmmRootSmiHandler, NULL,
            &rootSmiHandle);
    }
    if (EFI_ERROR(status)) {
        if (crbProtocol != NULL) {
            gBS->FreePool(crbProtocol);
        }
        if (fwCmdBuf != NULL) {
            FreePool(fwCmdBuf);
        }
        if (fwRspBuf != NULL) {
            FreePool(fwRspBuf);
        }
        gBS->FreePages(base, pages);
        return status;
    }

    /* An error return unloads this image, so none is allowed from here on:
     * the SMI handler is registered */
    SmmRegisterSwSmi();
    if (rootSmiHandle != NULL) {
        gSmst->SmmRegisterProtocolNotify(&gEfiSmmSwDispatch2ProtocolGuid,
            SmmSwDispatchNotify, &registration);
    }
    SmmTpmStart();
    if (!fwStarted) {
        gSmst->SmmRegisterProtocolNotify(&gWolfTpmPchSmmSpiProtocolGuid,
            SmmSpiNotify, &registration);
    }

    DEBUG((DEBUG_INFO, "WolfTpmSmm: %a, CRB at 0x%lx\n",
        FWTPM_GetVersionString(), base));
    return EFI_SUCCESS;
}
