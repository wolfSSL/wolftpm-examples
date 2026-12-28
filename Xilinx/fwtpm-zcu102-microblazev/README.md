# fwTPM on AMD Zynq UltraScale+ ZCU102 (MicroBlaze V soft core in the PL)

Firmware TPM 2.0 (from [wolfTPM](https://github.com/wolfSSL/wolfTPM) `fwtpm`) on a **MicroBlaze V** (RISC-V rv32imc) soft core in the programmable logic of an AMD **ZCU102** (`xczu9eg`). The TPM runs entirely in the PL, independent of the A53 and R5 processors, and is served over the board's PL UART with the raw swtpm + Microsoft-simulator ("mssim") framing, so the stock wolfTPM swtpm client drives it unmodified.

It shares its firmware shape with the SCU35 MicroBlaze V example. The ZCU102 has more block RAM, so the full RSA + ECC fwTPM fits in 1 MB of local BRAM without trimming.

## Status

| Item | Status |
|------|--------|
| PL design (`fpga/build_mbv.tcl`, Vivado 2025.1) | Built and timing-clean at 100 MHz (WNS 0.845 ns) |
| hello-world (banner + timer heartbeat) | Hardware-validated: banner and a 1 s heartbeat at 100 MHz |
| fwTPM over UART, full RSA + ECC | Hardware-validated: wolfTPM `wrap_test`, `native_test`, `caps`, keygen and PCR examples pass |
| SYSMONE1 entropy seed | Hardware-validated: seeds the Hash-DRBG on every boot |
| TPM 2.0 v1.85 PQC build (ECC + ML-DSA / ML-KEM) | Hardware-validated: wolfTPM `examples/pqc` pass for ML-DSA-44/65/87 and ML-KEM-512/768/1024, plus `pqc_mssim_e2e` |
| NV storage | Volatile (RAM); TPM state is lost when the PL is reloaded |

## Platform

- Core: MicroBlaze V, rv32imc (M + C, no atomics or FPU), no cache, reset vector `0x00000000`, 100 MHz from the 300 MHz Si570 user clock through a clocking wizard.
- Memory: 1 MB local BRAM (LMB) at `0x00000000` for code, data, heap and stack.
- Console and TPM transport: AXI UARTLite at `0x40600000` on the board's PL UART (`uart2_pl`, the third interface of the CP2108 USB-UART), 115200 8N1.
- Time base: AXI Timer at `0x41C00000` in 64-bit cascade mode.
- Entropy: System Management Wizard (SYSMONE1) at `0x44A30000`; noise in the temperature and supply ADC readings seeds the Hash-DRBG.
- Debug: MDM V over the board's USB-JTAG.
- PL resources: 3606 LUTs, 3048 registers, 256 of 912 BRAM tiles.

The design uses no PS interface, so it can be loaded on a board that has already booted Linux, and the TPM keeps running whatever the A53s do.

## Layout

```
firmware/
  common/              bare-metal MicroBlaze V HAL
    zcu102_mbv_board.h address map, clock and console settings
    mbv_uart.c/.h      AXI UARTLite driver
    mbv_time.c/.h      AXI Timer time base (64-bit cascade)
    startup.S          RV32 reset and C runtime start
    retarget.c         newlib stubs (printf to the UART, _sbrk heap)
  hello/               sanity image: banner + timer heartbeat
  fwtpm-mbv/           the fwTPM server
    main.c             HAL registration + UART swtpm/mssim command loop
    fwtpm_clock_mbv.c  clock HAL (AXI Timer) and entropy timer
    fwtpm_nv_ram.c     volatile NV backend
    fwtpm_trng_sysmon.c  SYSMONE1 seed source (default)
    user_settings.h    wolfSSL + wolfTPM configuration
    mbv-bram.ld        linker script (1 MB BRAM at 0x0)
fpga/
  build_mbv.tcl        Vivado batch build: block design -> bitstream, XSA, MMI
  make_bitbin.sh       place an ELF in the bitstream BRAM and make a .bit.bin
jtag_load.tcl          xsdb: program the PL and run an ELF over JTAG
```

## Prerequisites

- Vivado and Vitis 2025.1 (Vivado for the bitstream; the Vitis RISC-V toolchain for the firmware).
- wolfSSL and wolfTPM source trees. By default the Makefiles look for them as siblings of `wolftpm-examples`; set `WOLFSSL_DIR` and `WOLFTPM_DIR` otherwise. Validated with wolfSSL `9da0807a3` and wolfTPM `1523323`.
- A ZCU102 with its USB-UART connected, and either the USB-JTAG port or a booted PetaLinux with `fpgautil`.

## Build

```bash
# PL design (about 400 s; lower -jobs if Vivado runs out of memory)
cd fpga
vivado -mode batch -notrace -source build_mbv.tcl -tclargs -out build -jobs 4

# firmware
export PATH=<Xilinx>/2025.1/gnu/riscv/lin/riscv64-unknown-elf/bin:$PATH
cd ../firmware/hello     && make     # zcu102-mbv-hello.elf
cd ../fwtpm-mbv          && make     # zcu102-mbv-fwtpm.elf
```

The default fwTPM image (RSA + ECC) is 615 KB: text 327790, data 1744, bss 285968. `EXTRA_CFLAGS="-DFWTPM_ENABLE_PQC"` builds the TPM 2.0 v1.85 post-quantum variant instead: ECC + ML-DSA-44/65/87 + ML-KEM-512/768/1024, no RSA (668 KB: text 338754, data 1712, bss 327248). The SYSMON seed stays enabled with `EXTRA_CFLAGS` set. Run `make clean` before switching `EXTRA_CFLAGS` or `ENTROPY`; the Makefile does not track flag changes.

`ENTROPY=memuse` seeds the DRBG from wolfCrypt MemUse instead of the SYSMON. Avoid it on this design: the core has no cache, runs from single-cycle BRAM and shares its clock with the timer, so memory timing has no jitter and `FWTPM_Init` fails the SP800-90B repetition count test (`-294`, `ENTROPY_RT_E`).

## Run

Either load path works on a board running Linux from SD; neither touches the SD card or QSPI.

**Over JTAG** (USB-JTAG connected, `hw_server` reachable):

```bash
xsdb jtag_load.tcl fpga/build/zcu102_mbv.bit \
    firmware/fwtpm-mbv/zcu102-mbv-fwtpm.elf <cable serial>
```

The cable serial is optional with only one board on the JTAG server. Programming the PL and loading the 615 KB ELF through the debug module takes several minutes; the hello image loads in about 80 s.

**From Linux** (no cable): place the ELF in the bitstream and load it with the FPGA manager.

```bash
fpga/make_bitbin.sh fpga/build firmware/fwtpm-mbv/zcu102-mbv-fwtpm.elf fwtpm
# copy fpga/build/fwtpm.bit.bin to the board, then on the board:
fpgautil -b fwtpm.bit.bin -f Full
```

The PL loads in about 1.5 s and the fwTPM prints its banner on the PL UART:

```
fwTPM 0.1.0 initialized (CTX 64384 bytes)
Self-test:
  TPM2_Startup      rc=0x00000000 OK
  TPM2_GetRandom    rc=0x00000000 OK bytes=...
Serving TPM2 over UART (swtpm/mssim). No more console output.
```

**Drive it from the host** with the shared clients in `Microchip/miv-mpf300-splash/firmware/fwtpm/host-client/`: `fwtpm_uart_test.py` for a quick check, or `swtpm_uart_bridge.py` to put the UART behind wolfTPM's swtpm TCP transport and run the wolfTPM examples (wolfTPM built with `--enable-swtpm`):

```bash
python3 swtpm_uart_bridge.py /dev/ttyUSB<n> 2321 &
cd wolftpm && ./examples/wrap/wrap_test
```

For the post-quantum build, build the host wolfSSL with `--enable-mldsa --enable-mlkem` and wolfTPM with `--enable-swtpm --enable-pqc`, then run the examples in `examples/pqc/`, for example `./examples/pqc/mldsa_sign -mldsa=87` and `./examples/pqc/mlkem_encap -mlkem=1024`.

## Measured on hardware

Host-side wall time per wolfTPM example, through the 115200-baud UART bridge (ranges are across runs):

| Example | Time |
|---------|------|
| `wrap/caps` | 72 ms |
| `wrap/getrandom` | 36 ms |
| `pcr/extend` | 48 ms |
| `wrap/hmac` | 205-534 ms |
| `keygen/keygen -ecc` (P-256) | 440-772 ms |
| `keygen/create_primary -ecc` | 77 ms |
| `wrap/wrap_test` | 638-1225 s |
| `native/native_test` | 297-1019 s |

Post-quantum build, per TPM command over three runs, from the bridge log (a single value is the median and varied by 1 ms or less across runs; a range is the minimum and maximum). Each figure is the host round trip and includes the UART transfer, about 0.4 s for a 4.6 KB ML-DSA-87 signature):

| Parameter set | CreatePrimary | Sign (SignSequenceComplete) | Verify (VerifySequenceComplete) |
|---------------|---------------|-----------------------------|---------------------------------|
| ML-DSA-44 | 144 ms | 298-367 ms | 248 ms |
| ML-DSA-65 | 237 ms | 430-1029 ms | 341 ms |
| ML-DSA-87 | 319 ms | 621-1013 ms | 484 ms |

| Parameter set | CreatePrimary | Encapsulate | Decapsulate |
|---------------|---------------|-------------|-------------|
| ML-KEM-512 | 99 ms | 83 ms | 94 ms |
| ML-KEM-768 | 133 ms | 115 ms | 132 ms |
| ML-KEM-1024 | 166 ms | 162 ms | 186 ms |

ML-DSA signing time varies with the number of rejection-sampling rounds. The whole `examples/pqc/mldsa_sign` run (create, sign, verify) takes 0.8 s for ML-DSA-44 and 1.4-1.8 s for ML-DSA-87; `mlkem_encap` takes 0.3-0.6 s.

RSA-2048 key generation dominates the two long tests. Prime search is variable: a single RSA `CreatePrimary` or `Create` took from 71 s to about 13 minutes across runs on this 100 MHz core, so set host timeouts accordingly. ECC operations take well under a second.

## Security scope

This is a demonstration of a TPM on a soft core, not a hardened product:

- NV is volatile, so seeds, keys and NV indices do not survive a PL reload or power cycle.
- The bitstream is neither encrypted nor authenticated, and JTAG stays open; anyone with JTAG or readback access can read the TPM state from BRAM.
- Anything that can reconfigure the PL (Linux root via fpga-manager, or JTAG) can replace the TPM.

## See also

- `Xilinx/fwtpm-scu35-microblazev` - the same MicroBlaze V firmware on a Spartan UltraScale+ SCU35.
- `Xilinx/fwtpm-zcu102-r5` - fwTPM on the ZCU102 Cortex-R5, with QSPI NV and a Linux client over RPMsg.
- `Microchip/miv-mpf300-splash` - fwTPM on a Mi-V RV32 soft core, and the host clients used here.
