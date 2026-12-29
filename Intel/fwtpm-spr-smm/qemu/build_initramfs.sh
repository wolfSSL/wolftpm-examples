#!/bin/bash
# build_initramfs.sh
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

# Build a minimal initramfs for the QEMU guest: busybox, tpm2-tools and the
# wolfTPM /dev/tpmrm0 examples (built with --enable-devtpm --enable-pqc --disable-shared).
#
# Usage: build_initramfs.sh <wolftpm-devtpm-build-dir> <wolfssl-prefix> <out.cpio.gz>
set -e

WOLFTPM=$(realpath "$1")
WOLFSSL=$(realpath "$2")
OUT=$(realpath -m "$3")
HERE=$(dirname "$(realpath "$0")")
ROOT=$(mktemp -d)
trap 'rm -rf "$ROOT"' EXIT

mkdir -p "$ROOT"/{bin,sbin,dev,proc,sys,tmp,lib,lib64,usr/lib,wolftpm}

cp "$(command -v busybox)" "$ROOT/bin/"
for app in $("$ROOT/bin/busybox" --list); do
    [ "$app" = busybox ] || ln -sf busybox "$ROOT/bin/$app"
done

BINS="$(command -v tpm2) "
for ex in wrap/caps pqc/mldsa_sign pqc/mlkem_encap; do
    head -c 4 "$WOLFTPM/examples/$ex" | grep -q ELF || \
        { echo "$WOLFTPM/examples/$ex is not a binary: configure wolfTPM with --disable-shared" >&2; exit 1; }
    cp "$WOLFTPM/examples/$ex" "$ROOT/wolftpm/"
    BINS="$BINS $WOLFTPM/examples/$ex"
done
cp "$(command -v tpm2)" "$ROOT/bin/"
for t in getcap pcrread eventlog getrandom createprimary flushcontext \
         stirrandom evictcontrol readpublic; do
    ln -sf tpm2 "$ROOT/bin/tpm2_$t"
done

# tpm2-tools dlopen()s the device TCTI, so ldd does not see it
TCTI=$(PATH=$PATH:/usr/sbin:/sbin ldconfig -p | \
    awk '/libtss2-tcti-device.so.0 / {print $NF; exit}')
[ -n "$TCTI" ] || { echo "libtss2-tcti-device.so.0 not found" >&2; exit 1; }
LIBS="$TCTI"
for b in $BINS $TCTI; do
    LIBS="$LIBS $(LD_LIBRARY_PATH=$WOLFSSL/lib ldd "$b" | awk '/=> \//{print $3} /ld-linux/{print $1}')"
done
for l in $(echo $LIBS | tr ' ' '\n' | sort -u); do
    mkdir -p "$ROOT/$(dirname "$l")"
    cp -L "$l" "$ROOT/$l"
done
mkdir -p "$ROOT/usr/lib/x86_64-linux-gnu"
cp -L "$WOLFSSL"/lib/libwolfssl.so.* "$ROOT/usr/lib/x86_64-linux-gnu/" 2>/dev/null || true

install -m 0755 "$HERE/guest_init.sh" "$ROOT/init"

set -o pipefail
(cd "$ROOT" && find . | cpio -o -H newc --quiet | gzip -9) > "$OUT"
echo "initramfs: $OUT"
