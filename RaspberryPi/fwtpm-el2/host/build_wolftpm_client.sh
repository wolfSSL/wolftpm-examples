#!/bin/bash
# build_wolftpm_client.sh - cross-build the stock wolfTPM examples for the
# Linux that runs under the Raspberry Pi EL2 monitor
#
# Builds static wolfSSL and wolfTPM (Linux /dev/tpm0 transport, TPM 2.0 v1.85
# with ML-DSA and ML-KEM) from copies of the given source trees and links the
# examples statically, so the binaries run on any aarch64 Linux.
#
#   WOLFSSL_DIR  wolfSSL source tree   (default ../../../../wolfssl)
#   WOLFTPM_DIR  wolfTPM source tree   (default ../../../../wolftpm)
#   CROSS        toolchain prefix      (default aarch64-linux-gnu-)
#   OUT          output directory      (default ./build-aarch64)
#   TPM_DEV      TPM device node the examples open. Default: wolfTPM's own
#                choice, /dev/tpmrm0 then /dev/tpm0. Set TPM_DEV=/dev/fwtpm
#                for the driver's raw device, which carries the 8192-byte
#                messages ML-DSA-87 needs.
# Binaries land in $OUT/bin.
#
# Copyright (C) 2006-2026 wolfSSL Inc. GPLv3+ (see source headers).
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
WOLFSSL_DIR=$(cd "${WOLFSSL_DIR:-$HERE/../../../../wolfssl}" && pwd)
WOLFTPM_DIR=$(cd "${WOLFTPM_DIR:-$HERE/../../../../wolftpm}" && pwd)
CROSS=${CROSS:-aarch64-linux-gnu-}
OUT=$(realpath -m "${OUT:-$HERE/build-aarch64}")
JOBS=${JOBS:-$(nproc)}
HOST=aarch64-linux-gnu
# Given to make, not to configure: wolfTPM copies configure-time defines into
# options.h, which cannot hold a quoted string.
TPM_CFLAGS="-g -O2"
if [ -n "${TPM_DEV:-}" ]; then
    TPM_CFLAGS="$TPM_CFLAGS -DTPM2_LINUX_DEV=\\\"$TPM_DEV\\\""
fi

# The script removes and rebuilds its own bin, wolfssl and wolftpm
# directories under OUT, so OUT must be empty, new, or a previous output of
# this script, and must not overlap a source tree
MARK=.build_wolftpm_client
if [ -d "$OUT" ] && [ -n "$(ls -A "$OUT")" ] && [ ! -f "$OUT/$MARK" ]; then
    echo "OUT=$OUT is not empty and was not created by this script"; exit 1
fi
for src in "$WOLFSSL_DIR" "$WOLFTPM_DIR"; do
    case "$OUT/" in "$src/"*) echo "OUT must not be inside $src"; exit 1 ;; esac
    case "$src/" in "$OUT/"*) echo "OUT must not contain $src"; exit 1 ;; esac
done
mkdir -p "$OUT"
touch "$OUT/$MARK"
rm -rf "$OUT/bin"
mkdir -p "$OUT/bin"
PREFIX=$OUT/prefix

echo "== wolfSSL ($WOLFSSL_DIR)"
rm -rf "$OUT/wolfssl"
rsync -a --exclude .git "$WOLFSSL_DIR/" "$OUT/wolfssl/"
cd "$OUT/wolfssl"
[ -x configure ] || ./autogen.sh > /dev/null
make distclean > /dev/null 2>&1 || true
./configure --host=$HOST CC="${CROSS}gcc" \
    --prefix="$PREFIX" --enable-static --disable-shared \
    --enable-wolftpm --enable-keygen --disable-examples --disable-crypttests \
    --enable-mldsa --enable-mlkem --enable-experimental \
    > "$OUT/wolfssl-configure.log"
make -j"$JOBS" > "$OUT/wolfssl-make.log"
make install > /dev/null

echo "== wolfTPM ($WOLFTPM_DIR)"
rm -rf "$OUT/wolftpm"
rsync -a --exclude .git "$WOLFTPM_DIR/" "$OUT/wolftpm/"
cd "$OUT/wolftpm"
[ -x configure ] || ./autogen.sh > /dev/null
make distclean > /dev/null 2>&1 || true
./configure --host=$HOST CC="${CROSS}gcc" \
    --prefix="$PREFIX" --enable-static --disable-shared \
    --with-wolfcrypt="$PREFIX" --enable-devtpm --disable-fwtpm --enable-v185 \
    > "$OUT/wolftpm-configure.log"
# -all-static makes libtool link the examples fully static
make -j"$JOBS" CFLAGS="$TPM_CFLAGS" LDFLAGS="-all-static -L$PREFIX/lib" \
    > "$OUT/wolftpm-make.log"

echo "== examples"
find examples -type f -perm -u+x ! -name '*.sh' ! -name '*.py' -print0 |
while IFS= read -r -d '' f; do
    if file "$f" | grep -q "ELF 64-bit.*aarch64"; then
        cp "$f" "$OUT/bin/"
        "${CROSS}strip" "$OUT/bin/$(basename "$f")"
    fi
done
ls "$OUT/bin" | tr '\n' ' '
echo
