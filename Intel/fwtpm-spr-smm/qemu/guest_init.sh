#!/bin/sh
# guest_init.sh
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

# QEMU guest: report the TPM the kernel found, exercise it and print one
# GUEST-RESULT line.
mount -t proc proc /proc
mount -t sysfs sysfs /sys
mount -t devtmpfs devtmpfs /dev
mount -t securityfs securityfs /sys/kernel/security
export TPM2TOOLS_TCTI=device:/dev/tpmrm0
cd /wolftpm

FAILED=0
PASSED=0

# check <name> <command...>
check() {
    name=$1
    shift
    if "$@" > /tmp/out.txt 2>&1; then
        PASSED=$((PASSED + 1))
        echo "PASS: $name"
    else
        FAILED=$((FAILED + 1))
        echo "FAIL: $name"
        tail -n 5 /tmp/out.txt
    fi
}

# ML-DSA-87 responses do not fit the 4 KB TPM buffer of kernels before 7.5
kernel_has_8k_buffer() {
    major=$(uname -r | cut -d. -f1)
    minor=$(uname -r | cut -d. -f2)
    [ "$major" -gt 7 ] || { [ "$major" -eq 7 ] && [ "$minor" -ge 5 ]; }
}

pqc_tests() {
    for n in 44 65 87; do
        if [ "$n" = 87 ] && ! kernel_has_8k_buffer; then
            echo "SKIP: ML-DSA-87 sign/verify (kernel $(uname -r) has a 4 KB TPM buffer)"
        else
            check "ML-DSA-$n sign/verify" ./mldsa_sign -mldsa=$n
        fi
    done
    for n in 512 768 1024; do
        check "ML-KEM-$n encap/decap" ./mlkem_encap -mlkem=$n
    done
}

persistent_key() {
    tpm2_createprimary -C o -G ecc384 -c /tmp/k.ctx &&
    tpm2_readpublic -c /tmp/k.ctx -o /tmp/k1.pub &&
    tpm2_evictcontrol -C o -c /tmp/k.ctx 0x81000100 &&
    tpm2_flushcontext -t &&
    tpm2_readpublic -c 0x81000100 -o /tmp/k2.pub &&
    cmp /tmp/k1.pub /tmp/k2.pub &&
    tpm2_evictcontrol -C o -c 0x81000100
}

random() {
    tpm2_getrandom --hex 32 > /tmp/r1 && tpm2_getrandom --hex 32 > /tmp/r2 &&
    [ -s /tmp/r1 ] && ! cmp -s /tmp/r1 /tmp/r2
}

stir_random() {
    echo "additional input" > /tmp/stir &&
    tpm2_stirrandom /tmp/stir && random
}

clock_ms() {
    out=$(tpm2 readclock) &&
    echo "$out" | awk '$1 == "time:" && $2 ~ /^[0-9]+$/ {print $2; ok = 1; exit} END {exit !ok}'
}

# The gap is longer than one period of the 24-bit ACPI timer (4.7 s)
read_clock() {
    t1=$(clock_ms) && sleep 6 && t2=$(clock_ms) &&
    echo "TPM time $t1 ms, 6 s later $t2 ms" &&
    [ $((t2 - t1)) -ge 5500 ] && [ $((t2 - t1)) -le 9000 ]
}

# "bank index digest" of PCR 0-7 from tpm2_pcrread or tpm2_eventlog output
pcr_list() {
    tr 'A-F' 'a-f' | awk '$1 == "sha256:" || $1 == "sha384:" {b = $1}
        b != "" && $1 ~ /^[0-7]$/ && $2 == ":" {print b, $1, $3}' | sort
}

# Replaying the log has to give the PCR values
eventlog() {
    tpm2_eventlog /sys/kernel/security/tpm0/binary_bios_measurements \
        > /tmp/log.txt || return 1
    sed '1,/^pcrs:/d' /tmp/log.txt | pcr_list > /tmp/replayed
    tpm2_pcrread sha256:0,1,2,3,4,5,6,7+sha384:0,1,2,3,4,5,6,7 | pcr_list \
        > /tmp/live
    [ "$(wc -l < /tmp/live)" -eq 16 ] || { echo "PCRs not read"; return 1; }
    diff /tmp/replayed /tmp/live
}

spec_revision() {
    tpm2_getcap properties-fixed > /tmp/props &&
    grep -A2 TPM2_PT_REVISION /tmp/props | grep -q 'value: 1.85'
}

echo "=== kernel TPM driver"
uname -r
dmesg | grep -i tpm
ls -l /dev/tpm*
tpm2_getcap properties-fixed 2>/dev/null | grep -A2 -E \
    "TPM2_PT_FAMILY_INDICATOR|TPM2_PT_REVISION|TPM2_PT_MANUFACTURER|TPM2_PT_VENDOR_STRING_1"

echo "=== PCRs"
tpm2_pcrread sha256:0,1,2,3,4,5,6,7+sha384:0,7

echo "=== tests"
check "TPM 2.0 revision 1.85" spec_revision
check "event log matches PCR 0-7" eventlog
check "wolfTPM caps" ./caps
check "GetRandom" random
check "StirRandom" stir_random
check "ReadClock" read_clock
for alg in ecc384 rsa3072 rsa2048; do
    check "CreatePrimary $alg" tpm2_createprimary -C o -G $alg -c /tmp/p.ctx
    tpm2_flushcontext -t
done
check "persistent key (EvictControl)" persistent_key
pqc_tests

echo "=== $PASSED passed, $FAILED failed"
if [ "$FAILED" = 0 ] && [ "$PASSED" -gt 0 ]; then
    echo "GUEST-RESULT: PASS"
else
    echo "GUEST-RESULT: FAIL"
fi
poweroff -f
