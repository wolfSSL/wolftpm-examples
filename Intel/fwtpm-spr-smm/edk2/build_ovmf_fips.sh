#!/bin/bash
# build_ovmf_fips.sh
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

# Build OVMF with the wolfTPM fwTPM in SMM on the wolfCrypt FIPS Ready bundle.
#
# Usage: build_ovmf_fips.sh <edk2-dir> <fips-ready-dir> <wolftpm-dir> \
#                           [DEBUG|RELEASE] [-D NAME=VALUE ...]
#
# wolfCrypt checks an HMAC of its own code and constants before first use, and
# the expected value is part of the build. The first build gives the linked
# module, the bundle's fips-hash-offline.sh computes the value from it, and the
# second build includes it. The value differs for every compiler, target and
# source change.
set -e

EDK2=$(realpath "$1")
FIPS=$(realpath "$2")
WOLFTPM=$(realpath "$3")
shift 3
TARGET=DEBUG
case ${1:-} in DEBUG|RELEASE) TARGET=$1; shift ;; esac
HERE=$(dirname "$(realpath "$0")")
MODULE=Build/OvmfX64/${TARGET}_GCC/X64/WolfTpmPkg/WolfTpmSmm/WolfTpmSmm/DEBUG
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

core_hash() {
    cp "$EDK2/$MODULE/WolfTpmSmm.debug" "$TMP/module"
    bash "$FIPS/fips-hash-offline.sh" "$TMP/module" 2>"$TMP/err" > "$TMP/out" \
        || { cat "$TMP/err" >&2; return 1; }
    awk '$1 == "hash" {print $3}' "$TMP/out"
}

"$HERE/build_ovmf.sh" "$EDK2" "$FIPS" "$WOLFTPM" "$TARGET" \
    -D WOLFTPM_FIPS_READY=TRUE "$@"
HASH=$(core_hash)
[ "${#HASH}" -eq 128 ] || { echo "no in-core hash" >&2; exit 1; }

"$HERE/build_ovmf.sh" "$EDK2" "$FIPS" "$WOLFTPM" "$TARGET" \
    -D WOLFTPM_FIPS_READY=TRUE -D "FIPS_CORE_HASH=$HASH" "$@"
grep -qa "$HASH" "$EDK2/$MODULE/WolfTpmSmm.efi" \
    || { echo "the in-core hash is not in WolfTpmSmm.efi" >&2; exit 1; }
[ "$(core_hash)" = "$HASH" ] \
    || { echo "the in-core hash changed between the builds" >&2; exit 1; }
echo "FIPS in-core hash: $HASH"
