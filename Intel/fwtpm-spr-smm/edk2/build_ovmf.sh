#!/bin/bash
# build_ovmf.sh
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

# Build OVMF (X64, SMM, TPM2) with the wolfTPM fwTPM hosted in SMM.
#
# Usage: build_ovmf.sh <edk2-dir> <wolfssl-dir> <wolftpm-dir> [DEBUG|RELEASE]
#                      [-D NAME=VALUE ...]
#
# For the wolfCrypt FIPS Ready bundle use build_ovmf_fips.sh.
#
# Links the wolfSSL and wolfTPM sources into WolfTpmPkg, applies
# ovmf-wolftpm-smm.patch to the edk2 tree if it is not applied yet, and builds
# with WOLFTPM_SMM_ENABLE=TRUE. Output: <edk2>/Build/OvmfX64/<target>_GCC/FV.
set -e

EDK2=$(realpath "$1")
WOLFSSL=$(realpath "$2")
WOLFTPM=$(realpath "$3")
shift 3
TARGET=DEBUG
case ${1:-} in DEBUG|RELEASE) TARGET=$1; shift ;; esac
EXTRA=("$@")
HERE=$(dirname "$(realpath "$0")")

ln -sfn "$WOLFSSL" "$HERE/WolfTpmPkg/Library/WolfCryptLib/wolfssl"
ln -sfn "$WOLFTPM" "$HERE/WolfTpmPkg/WolfTpmSmm/wolftpm"

cd "$EDK2"
if ! grep -q WOLFTPM_SMM_ENABLE OvmfPkg/OvmfPkgX64.dsc; then
    git apply "$HERE/ovmf-wolftpm-smm.patch"
fi
[ -x BaseTools/Source/C/bin/GenFw ] || make -C BaseTools -j"$(nproc)"

export PACKAGES_PATH="$EDK2:$HERE"
# edksetup.sh parses the positional parameters when sourced
set --
# shellcheck disable=SC1091
source ./edksetup.sh
build -a X64 -t GCC -b "$TARGET" -p OvmfPkg/OvmfPkgX64.dsc \
    -D SMM_REQUIRE=TRUE -D TPM2_ENABLE=TRUE -D SECURE_BOOT_ENABLE=FALSE \
    -D WOLFTPM_SMM_ENABLE=TRUE -n "$(nproc)" "${EXTRA[@]}"
