# fwTPM on Raspberry Pi CM5 and CM4 in an EL2 monitor

Firmware TPM 2.0 (from [wolfTPM](https://github.com/wolfSSL/wolfTPM) `fwtpm`, TPM 2.0 v1.85 with ML-DSA and ML-KEM) for the Raspberry Pi Compute Module 5 (BCM2712, 4x Cortex-A76) and Compute Module 4 (BCM2711, 4x Cortex-A72), which have no TPM chip. The fwTPM runs in a small bare-metal monitor at EL2, which boots the stock Raspberry Pi OS kernel at EL1 behind a stage-2 translation that hides the monitor and the TPM state. Linux reaches the TPM by hypervisor call through an out-of-tree driver that provides `/dev/tpm0`.

EL2 is used because neither SoC has secure memory: all DRAM is reachable from both security states, so a TPM at EL3 or in OP-TEE would be readable by the kernel. Stage 2 is the only mechanism on these SoCs that withholds memory from a kernel.

TPM state persists across boots in an image sealed with a key derived from the OTP device private key, which the monitor then locks away from Linux. See [Persistent NV](#persistent-nv) and [Limits](#limits).

## Architecture

```
 EL0   wolfTPM examples, tpm2-tools                fwtpm-nvd
       /dev/tpm0, /dev/tpmrm0 (4096 bytes)    /dev/fwtpm (8192)    /dev/fwtpm-nv
 ------------------------------------------------------------------------------
 EL1   stock kernel + tpm_fwtpm_hvc.ko
       sees RAM without the boot firmware's page(s) at 0 and 0x200000-0x5fffff
 --------------------------- HVC ----------------------------------------------
 EL2   monitor: stage-2 map, PSCI, SoC device and VPU mailbox guards,
       PCIe window guard (CM5), RNG200 seed,
       wolfTPM fwTPM + wolfCrypt, NV journal sealed with AES-256-GCM
 --------------------------- SMC (CM5 only) -----------------------------------
 EL3   CM5: BL31 built into the Raspberry Pi firmware (PSCI)
```

| | CM5 | CM4 |
|---|---|---|
| Below the monitor | BL31 at `0x0-0x7ffff`, PSCI | boot stub and spin table in the first page, no runtime |
| Other cores | PSCI `CPU_ON` through BL31, redirected to the monitor | released from the spin table into the monitor; PSCI 0.2 over HVC from the monitor |
| Peripherals | above 4 GB | `0xfc000000-0xffffffff` |
| VPU mailbox addresses | physical | `0xc0000000` alias, first 1 GB only |
| RNG200 | the monitor's only | shared with the VPU firmware, never reset |
| PCIe | inbound windows guarded (NVMe, RP1) | not guarded |
| Overlay parameters | `headless`, `noemmc`, `nowifi` | `headless`, `nousb`, `nowifi` |
| Kernel, initramfs | `kernel_2712.img`, `initramfs_2712` | `kernel8.img`, `initramfs8` |

- **Boot.** The Raspberry Pi firmware loads one `kernel=` file at `0x200000` and enters it at EL2 with the device tree in `x0`. The file is the monitor padded to 4 MB followed by the uncompressed Linux `Image`, which runs from `0x600000`. `host/mkimage.py` builds it.
- **Self-test.** The boot self-test uses NULL-hierarchy keys and ends with `TPM2_Shutdown(CLEAR)`. The monitor then restarts the fwTPM from its journal, so Linux gets a TPM that has not been started, as after a reset.
- **Stage-2.** Identity map with a 40-bit IPA. Hidden: the monitor's 4 MB, the boot firmware's memory at address 0, the VPU mailbox page, the registers of SoC devices the device tree disables and, on CM5, the PCIe window register pages. A payload access to hidden memory gets a synchronous external abort (`SIGBUS` for a `/dev/mem` user). Interrupts are not virtualised; the payload owns the GIC.
- **Cores and PSCI.** On CM5, `HCR_EL2.TSC` traps the payload's SMCs and forwards them to BL31, except that PSCI `CPU_ON` gets a monitor entry stub, so every core gets the same stage-2 setup, and CPU suspend is reported as unsupported. On CM4 there is nothing at EL3: the monitor releases the other cores from the boot stub's spin table into its own entry, where they wait, and answers PSCI 0.2 over HVC (`CPU_ON`, `CPU_OFF`, `AFFINITY_INFO`, `MIGRATE_INFO_TYPE`); SMCs fail. `SYSTEM_RESET` and `SYSTEM_OFF` return, so Linux goes on to the watchdog, which also carries the `tryboot` flag. `firmware/soc/<soc>/smp.c`.
- **Device tree.** A firmware-applied overlay (`linux/fwtpm-cm5-overlay.dts`, `linux/fwtpm-cm4-overlay.dts`) marks the monitor `no-map` and adds the `wolfssl,fwtpm-hvc` node the driver binds to; on CM4 it also adds the `psci` node and switches the cores to `enable-method = "psci"`. The monitor does not start the payload when the reservation is missing or lacks `no-map`, or on CM4 when the cores still use the spin table.
- **TPM call.** `FWTPM_HVC_COMMAND` carries the physical address of an 8192-byte buffer, which must lie in one `/memory` range outside the hidden regions. The monitor copies the command into its own memory before parsing it and copies the response back. See `firmware/monitor/fwtpm_hvc.h`.
- **Preemption.** A command runs on its own stack in the monitor with physical interrupts routed to EL2; the first interrupt parks it and the call returns `FWTPM_HVC_PREEMPTED`. Linux takes the interrupt and calls `FWTPM_HVC_RESUME`, so RSA key generation does not hold a CPU with interrupts off. A second caller gets `FWTPM_HVC_E_BUSY` and retries.
- **FP/SIMD and caches.** The trap path is built with `-mgeneral-regs-only`; the vector registers are saved and restored around every command, and cleared before the monitor first enters Linux. `HCR_EL2.SWIO` makes Linux's set/way invalidates clean as well, so they cannot discard the monitor's data.
- **PCIe guard (CM5).** Each PCIe root complex reaches memory through up to ten inbound windows. Their register page is unmapped in stage 2 and emulated: a window is enabled only within `0x600000` to 4 GB (payload RAM, and any gaps in `/memory` there), the controller's own MSI page, or on pcie2 RP1's peripheral window, and the driver reads back what it wrote. Only a whole, aligned 32-bit access reaches a window register. The overlay gives pcie1 (NVMe) and pcie2 (RP1: USB, Ethernet, SD) power-of-two windows from 16 MB to 4 GB and moves RP1's DMA view to match; the 1.5 MB of payload RAM below 16 MB outside the kernel is reserved. Windows the boot firmware left open over hidden memory are closed at start, and a controller reset clears every window. The BCM2711's single main window always starts at address 0, so the CM4 has no equivalent. `firmware/soc/bcm2712/pcie_guard.c`.
- **SoC bus masters.** The monitor unmaps the registers of every SoC device in its table that the device tree disables, so Linux cannot program a disabled DMA engine by hand; a table entry missing from the tree is reported at boot. On CM5, `headless` disables the SoC DMA engines, V3D, the HEVC decoder, the PiSP back end, the HVS and HDMI pipeline, firmware KMS and the dwc2 USB controller; `noemmc` disables the eMMC controller (sdio1) and `nowifi` the Wi-Fi SDIO controller (sdio2). On CM4, `headless` disables the DMA engines, V3D, the HEVC decoder, the HVS, the TXP writeback, the HDMI pipeline and firmware KMS; `nousb` the xhci and dwc2 USB controllers; `nowifi` the Wi-Fi SDIO controller. The camera receivers are hidden whenever they are disabled. `firmware/common/dev_guard.c`, `firmware/soc/<soc>/dev_table.c`.
- **VPU mailbox.** The VPU firmware writes each property response to the address Linux gives it, with access to all memory. The mailbox page is unmapped: a property message must lie in payload RAM, is copied to a monitor buffer for the firmware, and the response is copied back when Linux reads it. Only the tags Raspberry Pi OS uses pass (firmware and board information, clocks, power, RTC, throttling, reboot notification, `vcgencmd`, and on CM4 the expander GPIOs that switch the eMMC supply); a message with any other tag, such as running VPU code, setting up GPU memory or VCHIQ, which hands the VPU an address for ongoing transfers, fails with the firmware's error status. Other channels are dropped. `firmware/common/mbox_guard.c`.
- **RNG.** The fwTPM's DRBG is seeded and reseeded from the SoC RNG200. The overlay disables it for Linux and the monitor unmaps it, so Linux's hardware randomness comes from the fwTPM (`tpm-rng-0`); without the overlay's change the fwTPM does not start. On CM4 the VPU firmware reads the RNG200 too, so the monitor enables it as Linux's BCM2711 driver does and never resets it.

## Persistent NV

The fwTPM keeps its NV (seeds, persistent objects, NV indexes) in a 128 KB RAM journal in monitor memory, through the wolfTPM NV HAL. It leaves and enters the monitor only as a sealed image:

- **Root key.** Before Linux runs, the monitor asks the VPU firmware for HMAC-SHA256 of a fixed label under OTP key 1 (the device private key, `rpi-fw-crypto`); HKDF-SHA256 turns it into a sealing key and a journal integrity key. The monitor then sets every firmware key lock (read, generate, sign, HMAC, usage), which hold until reset, and halts if one does not take while the device key is in use. The mailbox guard also keeps the firmware crypto tags from Linux.
- **Image.** AES-256-GCM over the used part of the journal, with an 80-byte header (magic, version, key source, length, region size, sequence number, lineage, seed check, nonce, tag; the first 48 bytes are additional data) and a 16-byte tail that marks the image's end. The lineage is a random ID chosen when the TPM gets new seeds and carried by every later image.
- **Load.** `config.txt` lists the image after the initramfs (`initramfs initramfs_2712,fwtpm-nv.bin followkernel`; `initramfs8` on CM4), so the firmware places it directly behind it. The monitor finds the tail at `linux,initrd-end`, unseals the image and moves `linux,initrd-end` back. An empty file means a new TPM. An image that does not authenticate, or has the other key source, stops the fwTPM from starting; Linux still boots and the file is left as it was.
- **Store.** Each NV change increments a generation counter returned with every TPM response; the driver then offers the sealed image on `/dev/fwtpm-nv`, and `fwtpm-nvd` writes it to `/boot/firmware/fwtpm-nv.bin` through a temporary file, `fsync` and `rename`. Changes within 500 ms are written once; a failed write is retried every 5 s.
- **A new TPM does not replace a stored one.** Without the image (for example `config.txt` does not list it) the monitor starts a TPM with new seeds, and it starts a new lineage when the TPM ends up with seeds other than the image's. Each image records a check of its seeds, so `TPM2_Clear` keeps the lineage. Before writing an image of another lineage, the daemon copies the file to `fwtpm-nv.bin.<lineage>.bak`; restore by renaming it back.
- **Orderly shutdown.** When stopped, `fwtpm-nvd` writes `shutdown` to `/dev/fwtpm-nv`; the driver sends `TPM2_Shutdown(CLEAR)` and seals the NV with no command in between, and the daemon stores the image. A clean reboot is then not a power loss (unsafe clock, dictionary-attack penalty).
- **Test key.** `NV_TEST_KEY=1` uses a fixed, public key when the OTP key is not programmed, so the flow can be tried without writing OTP. The monitor and driver say so at boot. Test-key and device-key images are not interchangeable.

## Layout

```
firmware/common/       startup and vectors, stage-1 and stage-2 tables, trapped-
                       access emulation, SoC device and mailbox guards, device
                       tree access, VPU mailbox, PL011, timer, RNG200, PSCI IDs,
                       newlib stubs, linker script
firmware/soc/bcm2712/  CM5: addresses (platform.h), SMC and PSCI through BL31,
                       PCIe inbound window guard, SoC device table
firmware/soc/bcm2711/  CM4: addresses, spin-table release and PSCI over HVC, SoC
                       device table
firmware/monitor/      fwTPM glue, HVC entry, NV image loading, firmware key
                       access, boot self-test, user_settings.h
firmware/test/         host tests (ASan, UBSan): device tree, PCIe and mailbox
                       guards, HVC entry, CM5 SMC filter, CM4 PSCI, firmware
                       key access, NV image loading and start-up
linux/                 device tree overlays
host/                  mkimage.py, rpi-try.sh (one-shot test boot)
```

The parts that are not Raspberry Pi specific are wolfTPM's fwTPM HVC port, [`src/fwtpm/ports/hvc`](https://github.com/wolfSSL/wolfTPM/tree/master/src/fwtpm/ports/hvc): the hypervisor call interface (`wolftpm/fwtpm/fwtpm_hvc.h`), the sealed NV image (`fwtpm_hvc_nv.c`), and the Linux `tpm_fwtpm_hvc` driver, `fwtpm-nvd` daemon, systemd unit and udev rule (`linux/`).

## Prerequisites

- A CM5 or CM4 running Raspberry Pi OS with the kernel headers installed, reachable over ssh. Tested: Debian 13; CM5 kernel 6.18.50 (16 KB pages), CM4 kernel 6.18.65 (4 KB pages).
- CM5: EEPROM bootloader 2026-06-17 or later for the per-operation firmware key locks (tested: 2026-09-25). Older versions only lock reads; a device-key build then halts at boot. CM4: the firmware on the boot partition provides the key service (tested: `start4.elf` 2026-09-14).
- For a device-key build, the OTP device private key programmed (`rpi-otp-private-key`), a one-time, irreversible write.
- Build host: `aarch64-none-elf-gcc` (tested 14.3) for the monitor, `aarch64-linux-gnu-gcc` for the examples, `dtc`, Python 3.
- wolfSSL and wolfTPM source trees, wolfTPM with the fwTPM HVC port (`src/fwtpm/ports/hvc`); the defaults are sibling directories of this repository.
- Optional, for the monitor console (115200): CM5, a 3.3 V UART on the debug pads (TP35 TX, TP36 RX, TP46 GND); CM4, a 3.3 V UART on GPIO14/15 (header pins 8, 10, GND 6) with `enable_uart=1` and `dtoverlay=disable-bt` in `config.txt`.

## Build

```sh
cd firmware/monitor
make WOLFSSL_DIR=/path/to/wolfssl WOLFTPM_DIR=/path/to/wolftpm
make image KERNEL=/path/to/kernel_2712.img \
    WOLFSSL_DIR=/path/to/wolfssl WOLFTPM_DIR=/path/to/wolftpm
```

For a CM4, add `PLATFORM=cm4` to both commands and use `KERNEL=/path/to/kernel8.img`. `KERNEL` is the arm64 `Image`, plain or gzip-compressed; the file from the board's `/boot/firmware` works as it is. The result is `fwtpm-<platform>.img` and `fwtpm-<platform>.dtbo`. Pass the same options to both commands; changing one rebuilds what depends on it.

| Option | Default | |
|---|---|---|
| `PLATFORM` | cm5 | `cm5` or `cm4`; objects go to `build/<PLATFORM>` |
| `NV` | 1 | persistent NV; 0 for volatile storage |
| `NV_TEST_KEY` | 0 | 1 falls back to the public test key when the OTP key is not set |
| `PCIE_GUARD` | 1 on cm5 | PCIe inbound window guard; its windows assume a 4 GB module |
| `SELFTEST` | 1 | boot self-test on the console |

The driver and daemon are in wolfTPM and build on the board against the running kernel's headers. `make install` also adds a udev rule giving the `tss` group `/dev/fwtpm`:

```sh
cd /path/to/wolftpm/src/fwtpm/ports/hvc/linux && make && sudo make install
sudo systemctl enable fwtpm-nvd
```

To run tpm2-abrmd on `/dev/fwtpm` instead of `/dev/tpm0` (Debian ships the daemon and the `tabrmd` client library separately):

```sh
sudo apt install tpm2-abrmd libtss2-tcti-tabrmd0
sudo mkdir -p /etc/systemd/system/tpm2-abrmd.service.d
printf '[Service]\nExecStart=\nExecStart=/usr/sbin/tpm2-abrmd --tcti=device:/dev/fwtpm\n' | \
    sudo tee /etc/systemd/system/tpm2-abrmd.service.d/fwtpm.conf
sudo systemctl daemon-reload && sudo systemctl restart tpm2-abrmd
```

Host tests (needs `dtc`):

```sh
make -C firmware/test check WOLFSSL_DIR=/path/to/wolfssl WOLFTPM_DIR=/path/to/wolftpm
```

The wolfTPM examples build on the board: wolfSSL with `--enable-wolftpm --enable-keygen --enable-mldsa --enable-mlkem --enable-experimental`, then wolfTPM with `--enable-devtpm --enable-v185`. For the raw device, add `CFLAGS='-DTPM2_LINUX_DEV=\"/dev/fwtpm\"'` to wolfTPM's `make`.

## Load and run

`host/rpi-try.sh` copies the image and overlay to the boot partition, creates an empty `fwtpm-nv.bin` if there is none, writes a `tryboot.txt` (the board's `config.txt` plus the lines below) and reboots once into it. `config.txt` is not changed, so the next reset boots the normal Linux; to make it permanent, add the lines to `config.txt`.

```sh
RPI_HOST=user@cm5 host/rpi-try.sh firmware/monitor/fwtpm-cm5.img firmware/monitor/fwtpm-cm5.dtbo
RPI_HOST=user@cm4 RPI_PLATFORM=cm4 \
    host/rpi-try.sh firmware/monitor/fwtpm-cm4.img firmware/monitor/fwtpm-cm4.dtbo
```

```
kernel=fwtpm-cm5.img
kernel_address=0x200000
os_check=0
auto_initramfs=0
initramfs initramfs_2712,fwtpm-nv.bin followkernel
dtoverlay=fwtpm-cm5
uart_2ndstage=1
```

On CM4 the names are `fwtpm-cm4.img`, `initramfs8` and `fwtpm-cm4`. `uart_2ndstage=1` sets up the UART for the monitor console. `fwtpm-nv.bin` must exist: the firmware drops the whole `initramfs` line when a file is missing. Builds without NV (`NV=0`) do not strip an image from the initramfs; boot them with `RPI_NVFILE=` (empty). `RPI_OVERLAY_ARGS=,headless,nowifi` gives `dtoverlay=fwtpm-cm5,headless,nowifi`, and `RPI_CONFIG` adds other `config.txt` lines. The CM4 `nousb` parameter also needs `otg_mode=0`: the stock `config.txt` sets `otg_mode=1` for CM4, which the firmware applies after the overlays and which turns xhci back on.

On the board:

```sh
dmesg | grep "started at EL"        # CPU: All CPU(s) started at EL1
dmesg | grep tpm_fwtpm_hvc          # interface v2, NV persistent (device key)
ls /dev/tpm0 /dev/tpmrm0 /dev/fwtpm /dev/fwtpm-nv
systemctl status fwtpm-nvd
sudo ./caps                         # wolfTPM examples
sudo tpm2_getcap properties-fixed
```

## Status

Both boards were verified with wolfTPM carrying the fwTPM HVC port ([wolfSSL/wolfTPM#692](https://github.com/wolfSSL/wolfTPM/pull/692)) and wolfSSL master `3fdff6299e`.

CM5 Rev 1.0 (4 GB), EEPROM bootloader 2026-09-25:

- Four cores at EL1; reboot and a four-core load work. A `/dev/mem` read of the monitor or BL31 ends in a bus error.
- Boot self-test at EL2: startup, capabilities, random, ECC P-256, RSA-2048, ML-DSA-65, ML-KEM-768.
- From Linux, stock wolfTPM examples pass: caps, getrandom, read_pcr, hash, hmac, create_primary, keygen and keyload (ECC, RSA, AES), quote, signed_timestamp, ecdh, encrypt_decrypt, seal, unseal, make_credential, extend, native_test, wrap_test, mldsa_sign (44, 65), mlkem_encap (512, 768, 1024), mldsa_verify_neg, mlkem_decap_neg, flush. ML-DSA-87 sign and verify pass through `/dev/fwtpm` (examples built with `TPM_DEV=/dev/fwtpm`).
- tpm2-tools 5.7 on `/dev/tpmrm0` and `/dev/tpm0`: getcap, pcrread, pcrextend, and create primary, create, load, sign, verify with ECC P-256. tpm2-abrmd 3.0.0 on `/dev/fwtpm`: RSA-2048 create primary, create, load and sign, concurrently with `/dev/tpmrm0` users.
- The FP/SIMD registers `v0`-`v31` are unchanged across 2000 commands and RSA key generation.
- NV with the test key: the endorsement key, a persistent key at `0x81000001` and an NV index survive reboot. An image with one byte changed is refused; restoring the stored one brings the state back. Booting without the image starts a new TPM and the old file is kept as `.bak`. After a clean reboot the TPM clock reads `safe: yes`, after a hard reset `safe: no`; `TPM2_Clear` keeps the lineage.
- Firmware key locks: tested without the tag allow-list, Linux read the key as locked (`0x1f01`) and its HMAC request failed with `KEY_LOCKED`; with it, those requests return status `0x80000001` from the guard. A device-key build on a board without the OTP key refuses to start the fwTPM and boots Linux.
- PCIe guard: NVMe, Ethernet and USB work through the narrowed windows. A window at CPU 0, or 4 KB at `0x5ff000`, is refused; one at `0x3f000000` is accepted. A 64-bit store over a remap register, and byte or halfword stores inside it, end in a bus error.
- SoC devices: with `headless,noemmc,nowifi` Linux boots without `/dev/dri` or MMC, Ethernet, NVMe and the examples work, and each hidden device page ends in a bus error. Without parameters only the RNG200 is hidden.
- VPU mailbox: the display, thermal readout, `vcgencmd`, `rpi-eeprom-update`, LED triggers, CPU frequency changes and reboot work; `vcmailbox 0x00010005` (not on the list) returns status `0x80000001` at once.

CM4 Rev 1.1 (4 GB, eMMC, Wi-Fi) on the CM4 IO board, firmware 2026-09-14, EEPROM bootloader 2025-02-11:

- Four cores at EL1 through PSCI over HVC; taking cores offline and back online works; a reboot from under the monitor returns to the normal boot. A `/dev/mem` read of the monitor, the boot stub's page or the RNG200 ends in a bus error.
- Boot self-test as on CM5. The same examples pass from Linux, with the same results, including ML-DSA-87 through `/dev/fwtpm`; tpm2-abrmd on `/dev/fwtpm`; FP/SIMD registers unchanged over 1000 commands.
- NV with the test key: persistent keys survive reboot and the clock reads `safe: yes` after a clean reboot. A device-key build on a board without the OTP key locks the firmware key, refuses to start the fwTPM and boots Linux.
- SoC devices: with `headless,nousb,nowifi` and `otg_mode=0`, ten device groups are hidden and end in a bus error; Ethernet, the eMMC root file system and the examples work. Without parameters the camera receivers, dwc2 and the RNG200 are hidden.
- VPU mailbox: `vcgencmd`, reboot and the eMMC supply GPIOs work; VCHIQ is refused.

Not tested: a programmed OTP device key, CM5 Lite, CM4 Lite, other memory sizes, Raspberry Pi 5 and 4, EEPROM secure boot, kernels other than 6.18, a PCIe card in the CM4 IO board slot.

## Measurements

Monitor with the default options (`-Os`, wolfCrypt small-code options): 523,152 bytes text on CM5 and 522,480 on CM4, 3,424 data, about 920,000 bss (of which `FWTPM_CTX` 194,632, the NV journal 131,072, the sealing buffer 131,168, the command stack 65,536, the stage-2 tables for trapped pages 49,152 and the mailbox buffer 8,192). The heap peaks at 157,128 bytes on CM5 and 153,512 on CM4, the boot stack at 17,456.

fwTPM command times in the boot self-test (one core, generic timer), CM5 / CM4:

| Algorithm | Create primary | Sign / encapsulate | Verify / decapsulate |
|---|---|---|---|
| ECC P-256 | 0.208 / 0.551 ms | 0.121 / 0.226 ms | 0.241 / 0.435 ms |
| RSA-2048 | 544 / 444 ms | 3.4 / 6.8 ms | 0.100 / 0.188 ms |
| ML-DSA-65 | 0.640 / 1.369 ms | 1.077 / 2.058 ms | 0.468 / 0.887 ms |
| ML-KEM-768 | 0.301 / 0.748 ms | 0.152 / 0.302 ms | 0.289 / 0.575 ms |

RSA key generation time depends on the prime search; single runs are shown. On CM5, without the small-code options in `user_settings.h` and with `OPT=-O2`, text is 1,211,536 bytes and ECC and post-quantum commands are 1.3 to 3 times faster; the first RSA-2048 primary from Linux took 626 ms against 665 ms.

From Linux on CM5, a raw `TPM2_GetRandom` round trip through `/dev/tpm0` takes 0.011 ms. A cached RSA-2048 primary takes 25 ms through `/dev/tpmrm0`.

NV on CM5: after the example suite the sealed image is 12.6 to 17.9 KB. `FWTPM_Init` on a loaded image takes 0.18 ms; storing an image with `fwtpm-nvd` 23 ms. For one run of the example suite the daemon wrote 60 files without the 500 ms delay and 5 with it.

Effect of a long command on the calling CPU (CM5, `-O2` build), measured with a 1 ms sleep loop pinned to each core while RSA primary keys are created from a process pinned to core 2:

| | Command time | Worst wake-up delay, calling core | Other cores |
|---|---|---|---|
| RSA-2048, no preemption | 0.19 - 0.45 s | 453 ms | 1.3 ms |
| RSA-4096, no preemption | 1.5 - 2.7 s | 2653 ms | 3.4 ms |
| RSA-2048, preemption | 0.12 - 0.50 s | 4.5 ms | 2.2 ms |
| RSA-4096, preemption | 1.1 - 4.3 s | 3.4 ms | 5.1 ms |

The idle baseline is 0.5 ms.

## Limits

- **Rollback.** Linux can put back an older sealed image, which the monitor accepts. Preventing this needs a monotonic counter Linux cannot reset, such as eMMC RPMB or OTP bits.
- **Lost changes.** An NV change in the last 500 ms before a crash or power loss is not stored, nor one made after `fwtpm-nvd` stopped.
- **Test key.** An image sealed with `NV_TEST_KEY=1` can be read and forged by anyone.
- **DMA, CM5.** The PCIe guard covers NVMe and every RP1 device. Without `headless` (and `noemmc`, `nowifi`) the SoC DMA engines, V3D, the video, display and camera blocks and the SD controllers stay with the kernel, which can program them to reach hidden memory. The SD controller the board boots from cannot be disabled.
- **DMA, CM4.** The Ethernet MAC, the eMMC controller and PCIe always stay with the kernel and can reach hidden memory, as can the devices `headless`, `nousb` and `nowifi` would disable when they are not used.
- **VPU firmware requests.** The mailbox tag list is what Raspberry Pi OS was seen to use; a feature needing another tag fails until it is added to `mbox_guard.c`. On CM4 the services behind VCHIQ (the legacy camera stack, firmware audio) are not available.
- **Lower layers.** The VPU firmware can read all DRAM, and on CM5 so can BL31.
- **Boot trust.** Without Raspberry Pi EEPROM secure boot, anyone who can write the boot partition can replace the monitor, and with it read the OTP-derived key.
- **Firmware memory and PCIe, CM5.** The PCIe windows are power-of-two blocks, so they also cover the memory below 4 GB that the firmware keeps out of `/memory`; a PCIe device can reach it.
- **Memory size.** On CM5 the PCIe windows in the overlay cover 4 GB. On a smaller module they also cover addresses with no RAM; on a larger one, RAM above 4 GB is not reachable by PCIe DMA. TPM buffers must be below 4 GB.
- **Shared UART.** After Linux starts, the monitor still prints a few lines (secondary cores, refused windows, stage-2 faults) on the UART Linux drives, dropping characters rather than waiting.
- **No KVM.** Linux runs at EL1.
- **CPU power states.** PSCI CPU suspend is not offered; the stock device trees define no idle states. On CM5, CPU hotplug re-online does not work on this firmware with or without the monitor.
- **4096 bytes.** The Linux TPM core and tpm2-tss (tpm2-abrmd included) limit a command or response to 4096 bytes. ML-DSA-87 signatures (about 4.7 KB) need a client such as wolfTPM on `/dev/fwtpm`, which has no resource manager.
- **A parked command** stays parked until it is resumed; a payload that never resumes it only denies itself the TPM.

## See also

- [wolfTPM fwTPM documentation](https://github.com/wolfSSL/wolfTPM/tree/master/docs/fwtpm)
- [NVIDIA/fwtpm-jetson-optee](../../NVIDIA/fwtpm-jetson-optee) for a fwTPM with a Linux kernel driver on a SoC that has secure memory
