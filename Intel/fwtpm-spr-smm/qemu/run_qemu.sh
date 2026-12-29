#!/bin/bash
# run_qemu.sh
#
# Copyright (C) 2006-2026 wolfSSL Inc.
#
# This file is part of wolfTPM.
#
# wolfTPM is free software; you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 3 of the License, or
# (at your option) any later version.
#
# wolfTPM is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program; if not, write to the Free Software
# Foundation, 51 Franklin Street, Fifth Floor, Boston, MA 02110-1335, USA

# QEMU q35 with SMM and an OVMF build that carries the wolfTPM fwTPM
# in SMM (WOLFTPM_SMM_ENABLE=TRUE). No QEMU TPM device: the guest finds the
# TPM through the firmware's ACPI TPM2 table and SSDT.
#
# Environment:
#   OVMF_CODE / OVMF_VARS  firmware from Build/OvmfX64/<target>_GCC/FV
#   KERNEL                 guest bzImage with CONFIG_TCG_CRB=y
#   INITRD                 initramfs from build_initramfs.sh
#   RUNDIR                 logs (default ./run)
#   TIMEOUT                seconds before QEMU is stopped (default 300)
#   QEMU_ACCEL / QEMU_CPU  default KVM with the host CPU when /dev/kvm is
#                          usable; under TCG use a concrete model, as OVMF's
#                          SMM relocation hangs with -cpu max (5-level paging)
#
# Exits 0 only when the guest reports that every test passed and powers off.
set -eo pipefail

: "${OVMF_CODE:?set OVMF_CODE}"
: "${OVMF_VARS:?set OVMF_VARS}"
: "${KERNEL:?set KERNEL}"
: "${INITRD:?set INITRD}"
# Relative inputs are relative to the caller's directory
for v in OVMF_CODE OVMF_VARS KERNEL INITRD; do
    declare "$v=$(realpath -m "${!v}")"
done
RUNDIR=$(realpath -m "${RUNDIR:-./run}")
mkdir -p "$RUNDIR"
cd "$RUNDIR"
[ -f vars.fd ] || cp "$OVMF_VARS" vars.fd

if [ -z "${QEMU_ACCEL:-}" ]; then
    QEMU_ACCEL=tcg
    if [ -r /dev/kvm ] && [ -w /dev/kvm ]; then QEMU_ACCEL=kvm; fi
fi
if [ -z "${QEMU_CPU:-}" ]; then
    QEMU_CPU=Icelake-Server
    if [ "$QEMU_ACCEL" = kvm ]; then QEMU_CPU=host; fi
fi

rm -f guest.log ovmf.log
QEMU_OK=1
timeout "${TIMEOUT:-300}" qemu-system-x86_64 -machine q35,smm=on,accel=$QEMU_ACCEL -cpu "$QEMU_CPU" \
    -m 2048 -smp 2 \
    -nographic -no-reboot \
    -global driver=cfi.pflash01,property=secure,value=on \
    -global ICH9-LPC.disable_s3=1 \
    -drive if=pflash,format=raw,unit=0,readonly=on,file="$OVMF_CODE" \
    -drive if=pflash,format=raw,unit=1,file=vars.fd \
    -debugcon file:ovmf.log -global isa-debugcon.iobase=0x402 \
    -kernel "$KERNEL" -initrd "$INITRD" \
    -append "console=ttyS0 quiet loglevel=4 rdinit=/init panic=-1" \
    < /dev/null | tee guest.log || { QEMU_OK=0; echo "QEMU stopped with an error or timed out"; }

if [ "$QEMU_OK" = 1 ] && tr -d '\r' < guest.log | grep -qx 'GUEST-RESULT: PASS'; then
    echo "run_qemu: PASS"
else
    echo "run_qemu: FAIL (logs in $RUNDIR)"
    exit 1
fi
