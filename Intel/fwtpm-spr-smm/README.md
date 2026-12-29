# fwTPM in x86 System Management Mode (SMM)

The wolfTPM firmware TPM (TPM 2.0 v1.85, with ML-DSA and ML-KEM) as an edk2 SMM driver, for x86 servers with no TPM chip. The standard Linux `tpm_crb` driver uses it unmodified. The cryptography is wolfCrypt, either from a wolfSSL release or from the wolfSSL FIPS Ready bundle.

FIPS Ready is not a FIPS validated module. It is for evaluation and development.

## How it works

`WolfTpmSmm` puts a TCG Command Response Buffer (CRB) in reserved memory. `WolfTpmAcpi` announces it to the OS with a TPM2 table and an SSDT. The OS writes a command to the buffer and calls the ACPI start method, which raises a software SMI. The driver copies the command into SMRAM, runs it and writes the response back.

TPM state is kept in SMRAM and is lost at reset, unless the build names an SPI flash area. That needs the PCH SMM SPI protocol from the platform. If the flash area cannot be used, or the FIPS self-test fails, the driver logs an error and the OS sees no TPM.

## Layout

| Path | Contents |
|---|---|
| `edk2/WolfTpmPkg` | The SMM and ACPI drivers, the wolfCrypt library modules, `user_settings.h` |
| `edk2/ovmf-wolftpm-smm.patch` | Adds the TPM to OVMF and measures the UEFI boot into it |
| `edk2/build_ovmf.sh`, `edk2/build_ovmf_fips.sh` | Build OVMF with wolfSSL or with the FIPS Ready bundle |
| `qemu/run_qemu.sh` | Boots the guest on the OVMF build |
| `qemu/build_initramfs.sh`, `qemu/guest_init.sh` | The guest and its tests |

## Build and run in QEMU

Tested on Ubuntu 24.04 (gcc 13.3) with `edk2-stable202608` including its submodules, wolfSSL 5.9.6 and wolfTPM commit `ba57f58480d4`. The edk2 build needs `build-essential nasm iasl uuid-dev python3`; the guest needs `busybox-static cpio tpm2-tools qemu-system-x86`.

Build the firmware. The FIPS script builds twice, because the in-core integrity hash is computed from the first build and stored in the second:

```
edk2/build_ovmf_fips.sh <edk2> <wolfssl-fips-ready> <wolftpm> RELEASE
```

For a wolfSSL release without FIPS:

```
edk2/build_ovmf.sh <edk2> <wolfssl> <wolftpm> RELEASE
```

Build the guest from a wolfTPM tree configured with `--enable-devtpm --enable-pqc --disable-shared`, then boot it. `KERNEL` needs `CONFIG_TCG_CRB=y`:

```
qemu/build_initramfs.sh <wolftpm-devtpm> <wolfssl-prefix> initrd.cpio.gz
FV=<edk2>/Build/OvmfX64/RELEASE_GCC/FV
OVMF_CODE=$FV/OVMF_CODE.fd OVMF_VARS=$FV/OVMF_VARS.fd \
    KERNEL=<bzImage> INITRD=initrd.cpio.gz qemu/run_qemu.sh
```

It ends with `run_qemu: PASS`. ML-DSA-87 is skipped on kernels with a 4 KB TPM buffer (Linux before v7.5), because its signature is 4627 bytes.

## Drivers for a server BIOS

`WolfTpmPkg.dsc` builds the two drivers on their own, as `.efi` and `.depex` files. Pack them as FFS files with `GenSec` and `GenFfs` to add them to a BIOS image:

| Option | Meaning |
|---|---|
| `SW_SMI_VALUE` | Software SMI value, which must be free on the platform (default `0xA5`) |
| `NV_FLASH_ADDRESS`, `NV_FLASH_SIZE` | SPI flash area for the TPM state, a multiple of 8 KB for two journal regions, for example `0x20000` bytes. It must be reserved for the TPM, and erased before first use |
| `NV_KEY_LABEL` | Label hashed with the CPU's PPIN into the journal key. Changing it makes the stored state unreadable |
| `WOLFTPM_FIPS_READY`, `FIPS_CORE_HASH` | FIPS Ready build and its in-core hash. The hash differs from the OVMF one; compute it as `build_ovmf_fips.sh` does |

The TPM clock comes from `TimerLib`, which has to count in 64 bits. The build uses the TSC frequency from CPUID leaf 0x15. If the CPU does not report its crystal frequency there, set `PcdCpuCoreCrystalClockFrequency`.

## Tested on hardware

The drivers were tested on a Sapphire Rapids server board with an engineering sample CPU. They were added to the vendor's BIOS image, with FIPS Ready and the state in SPI flash. The FIPS self-test passed at boot, keys survived a warm reboot and a 30 s power cut, and all ML-DSA and ML-KEM parameter sets passed (ML-DSA-87 on a kernel with an 8 KB TPM buffer).

## Limits

- The TPM shares CPU cores and caches with the OS. All cores wait in SMM while a command runs.
- The journal key comes from the PPIN, which the OS can read. It detects corruption and a journal from another CPU, not tampering.
- SPI flash holds the TPM's secrets unencrypted. The journal has the hierarchy seeds, authorization values and private keys. Anyone who can read the flash, with a programmer or from an OS that can read the BIOS region, can copy them. An older copy of the journal is also accepted, so state can be rolled back. A product needs protected storage and a device secret from the platform.
- The platform hierarchy has an empty password. OVMF sets a random one before the OS starts. A BIOS that uses the stand-alone drivers has to set or disable it itself.
- A flash failure blocks the stored state. If it happens at boot there is no TPM for that boot. If it happens later, commands that store state fail.
- The TPM starts in the DXE phase, so earlier boot stages are not measured into it. The stand-alone drivers from `WolfTpmPkg.dsc` do not add boot measurement to the BIOS; only the OVMF patch does.
- The TPM page in the OVMF setup menu does not know this TPM and shows none.
- With the FIPS Ready bundle the TPM still reports FIPS 140-3 in its `TPM_PT_MODES` property, although FIPS Ready is not validated.
