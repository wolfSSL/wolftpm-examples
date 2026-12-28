## @file
#  Builds the wolfTPM SMM fwTPM driver and its ACPI driver as stand-alone .efi
#  and .depex files, to be packed as FFS files (GenSec, GenFfs) and added to
#  an existing (binary) platform firmware image, such
#  as a server BIOS. No PEI module and no Tcg2Dxe hook: the OS reaches
#  the fwTPM through the TPM2 table and SSDT published by WolfTpmAcpi.
#
#  Build (from the edk2 tree, PACKAGES_PATH including this directory):
#    build -a X64 -t GCC -b RELEASE -p WolfTpmPkg/WolfTpmPkg.dsc \
#      -D SW_SMI_VALUE=0xA5 -D SERIAL_DEBUG=TRUE
#
#  Copyright (C) 2006-2026 wolfSSL Inc.
#
#  This file is part of wolfTPM.
#
#  wolfTPM is free software; you can redistribute it and/or modify
#  it under the terms of the GNU General Public License as published by
#  the Free Software Foundation; either version 3 of the License, or
#  (at your option) any later version.
#
#  wolfTPM is distributed in the hope that it will be useful,
#  but WITHOUT ANY WARRANTY; without even the implied warranty of
#  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#  GNU General Public License for more details.
#
#  You should have received a copy of the GNU General Public License
#  along with this program; if not, write to the Free Software
#  Foundation, 51 Franklin Street, Fifth Floor, Boston, MA 02110-1335, USA
##

[Defines]
  PLATFORM_NAME           = WolfTpmPkg
  PLATFORM_GUID           = 3f0b4c62-5a8e-4d2b-9a3c-7e1f2d4b8c91
  PLATFORM_VERSION        = 0.1
  DSC_SPECIFICATION       = 0x0001001C
  OUTPUT_DIRECTORY        = Build/WolfTpmPkg
  SUPPORTED_ARCHITECTURES = X64
  BUILD_TARGETS           = DEBUG|RELEASE
  SKUID_IDENTIFIER        = DEFAULT

  DEFINE SW_SMI_VALUE     = 0xA5
  DEFINE SERIAL_DEBUG     = TRUE
  # TPM state in SPI flash through the PCH SMM SPI protocol (0 = SMRAM only).
  # The area holds two journal regions, for example 0x20000 for two of 64 KB.
  DEFINE NV_FLASH_ADDRESS = 0x0
  DEFINE NV_FLASH_SIZE    = 0x0
  # Label hashed with the CPU's PPIN into the journal integrity key. A TPM state
  # written under another label is not accepted.
  DEFINE NV_KEY_LABEL     = wolfTPM NV key v1
  # wolfCrypt from the FIPS Ready bundle. FIPS_CORE_HASH is the in-core
  # integrity hash of this build, see build_ovmf_fips.sh.
  DEFINE WOLFTPM_FIPS_READY = FALSE
  DEFINE FIPS_CORE_HASH     = 0

!include MdePkg/MdeLibs.dsc.inc

[LibraryClasses]
  BaseLib|MdePkg/Library/BaseLib/BaseLib.inf
  BaseMemoryLib|MdePkg/Library/BaseMemoryLibRepStr/BaseMemoryLibRepStr.inf
  CpuLib|MdePkg/Library/BaseCpuLib/BaseCpuLib.inf
  IoLib|MdePkg/Library/BaseIoLibIntrinsic/BaseIoLibIntrinsic.inf
  PcdLib|MdePkg/Library/BasePcdLibNull/BasePcdLibNull.inf
  PciLib|MdePkg/Library/BasePciLibCf8/BasePciLibCf8.inf
  PciCf8Lib|MdePkg/Library/BasePciCf8Lib/BasePciCf8Lib.inf
  PrintLib|MdePkg/Library/BasePrintLib/BasePrintLib.inf
  SynchronizationLib|MdePkg/Library/BaseSynchronizationLib/BaseSynchronizationLib.inf
  TimerLib|UefiCpuPkg/Library/CpuTimerLib/BaseCpuTimerLib.inf
  RngLib|MdePkg/Library/BaseRngLib/BaseRngLib.inf
  IntrinsicLib|CryptoPkg/Library/IntrinsicLib/IntrinsicLib.inf
  UefiBootServicesTableLib|MdePkg/Library/UefiBootServicesTableLib/UefiBootServicesTableLib.inf
  UefiDriverEntryPoint|MdePkg/Library/DynamicStackCookieEntryPointLib/UefiDriverEntryPoint.inf
  RegisterFilterLib|MdePkg/Library/RegisterFilterLibNull/RegisterFilterLibNull.inf
!if $(WOLFTPM_FIPS_READY) == TRUE
  WolfCryptLib|WolfTpmPkg/Library/WolfCryptLib/WolfCryptLibFips.inf
!else
  WolfCryptLib|WolfTpmPkg/Library/WolfCryptLib/WolfCryptLib.inf
!endif
!if $(SERIAL_DEBUG) == TRUE
  DebugLib|MdePkg/Library/BaseDebugLibSerialPort/BaseDebugLibSerialPort.inf
  SerialPortLib|MdeModulePkg/Library/BaseSerialPortLib16550/BaseSerialPortLib16550.inf
  PlatformHookLib|MdeModulePkg/Library/BasePlatformHookLibNull/BasePlatformHookLibNull.inf
  DebugPrintErrorLevelLib|MdePkg/Library/BaseDebugPrintErrorLevelLib/BaseDebugPrintErrorLevelLib.inf
!else
  DebugLib|MdePkg/Library/BaseDebugLibNull/BaseDebugLibNull.inf
!endif

[LibraryClasses.common.DXE_DRIVER]
  MemoryAllocationLib|MdePkg/Library/UefiMemoryAllocationLib/UefiMemoryAllocationLib.inf

[LibraryClasses.common.DXE_SMM_DRIVER]
  MemoryAllocationLib|MdePkg/Library/SmmMemoryAllocationLib/SmmMemoryAllocationLib.inf
  SmmServicesTableLib|MdePkg/Library/SmmServicesTableLib/SmmServicesTableLib.inf

[PcdsFixedAtBuild]
  gWolfTpmPkgTokenSpaceGuid.PcdWolfTpmSwSmiValue|$(SW_SMI_VALUE)
  gWolfTpmPkgTokenSpaceGuid.PcdWolfTpmNvFlashAddress|$(NV_FLASH_ADDRESS)
  gWolfTpmPkgTokenSpaceGuid.PcdWolfTpmNvFlashSize|$(NV_FLASH_SIZE)
  gWolfTpmPkgTokenSpaceGuid.PcdWolfTpmNvKeyLabel|"$(NV_KEY_LABEL)"
  # COM1 (legacy 0x3F8), 115200 8N1
  gEfiMdeModulePkgTokenSpaceGuid.PcdSerialUseMmio|FALSE
  gEfiMdeModulePkgTokenSpaceGuid.PcdSerialRegisterBase|0x3F8
  gEfiMdeModulePkgTokenSpaceGuid.PcdSerialBaudRate|115200
  gEfiMdeModulePkgTokenSpaceGuid.PcdSerialClockRate|1843200
  gEfiMdePkgTokenSpaceGuid.PcdDebugPropertyMask|0x07
  gEfiMdePkgTokenSpaceGuid.PcdDebugPrintErrorLevel|0x80000042

[Components]
  WolfTpmPkg/WolfTpmSmm/WolfTpmSmm.inf
  WolfTpmPkg/WolfTpmAcpi/WolfTpmAcpi.inf

[BuildOptions]
!if $(WOLFTPM_FIPS_READY) == TRUE
  GCC:*_*_*_CC_FLAGS = -DWOLFTPM_SMM_FIPS_READY
!if "$(FIPS_CORE_HASH)" != "0"
  GCC:*_*_*_CC_FLAGS = -DWOLFCRYPT_FIPS_CORE_HASH_VALUE=$(FIPS_CORE_HASH)
!endif
!endif
