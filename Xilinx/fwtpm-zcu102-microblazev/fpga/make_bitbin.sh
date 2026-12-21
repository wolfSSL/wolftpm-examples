#!/bin/bash
# make_bitbin.sh -- place a MicroBlaze V ELF in the local BRAM of the PL
# bitstream and convert it to a .bit.bin that Linux fpga-manager can load,
# so the fwTPM starts as soon as the PL is configured (no JTAG cable needed).
#
# Usage (Vivado settings64.sh sourced, for updatemem and bootgen):
#   make_bitbin.sh <build dir with zcu102_mbv.bit/.mmi> <app.elf> <out name>
#
# On the board (PetaLinux):
#   fpgautil -b <out name>.bit.bin -f Full
#
# Copyright (C) 2006-2026 wolfSSL Inc.

set -euo pipefail

if [ $# -ne 3 ]; then
    echo "usage: $0 <build dir> <app.elf> <out name>" >&2
    exit 1
fi

BUILD=$(cd "$1" && pwd)
ELF=$(cd "$(dirname "$2")" && pwd)/$(basename "$2")
OUT=$3

cd "$BUILD"
updatemem -force -meminfo zcu102_mbv.mmi -data "$ELF" -bit zcu102_mbv.bit \
    -proc zcu102_mbv_i/microblaze_riscv_0 -out "$OUT.bit"
printf 'all:\n{\n  [destination_device = pl] %s.bit\n}\n' "$OUT" > "$OUT.bif"
bootgen -arch zynqmp -image "$OUT.bif" -process_bitstream bin -w on
echo "Wrote $BUILD/$OUT.bit and $BUILD/$OUT.bit.bin"
