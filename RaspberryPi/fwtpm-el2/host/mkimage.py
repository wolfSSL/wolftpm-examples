#!/usr/bin/env python3
# mkimage.py - build the kernel= file for the Raspberry Pi EL2 monitor
#
# Pads the monitor to its reserved size and appends the Linux arm64 Image, so
# the EEPROM bootloader places the kernel 2 MB aligned right after the
# monitor. The monitor's image header then gets the size of the whole thing
# (monitor plus the kernel's own image_size, which includes its BSS) so the
# bootloader keeps the device tree and the initramfs clear of it.
#
# Copyright (C) 2006-2026 wolfSSL Inc. GPLv3+ (see source headers).

import argparse
import gzip
import struct
import sys

ARM64_MAGIC = b"ARM\x64"


def header(image, name):
    if len(image) < 64 or image[56:60] != ARM64_MAGIC:
        sys.exit("%s: not an arm64 Image" % name)
    return struct.unpack_from("<QQ", image, 8)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--monitor-size", type=lambda v: int(v, 0),
                    default=0x400000)
    ap.add_argument("monitor")
    ap.add_argument("kernel", help="arm64 Image, optionally gzip compressed")
    ap.add_argument("output")
    args = ap.parse_args()

    with open(args.monitor, "rb") as f:
        monitor = f.read()
    with open(args.kernel, "rb") as f:
        kernel = f.read()
    if kernel[:2] == b"\x1f\x8b":
        kernel = gzip.decompress(kernel)

    # the monitor's header carries the MONITOR_SIZE it was built with
    _, built_size = header(monitor, args.monitor)
    if built_size != args.monitor_size:
        sys.exit("%s: built for a monitor size of 0x%x, not 0x%x"
                 % (args.monitor, built_size, args.monitor_size))
    text_offset, image_size = header(kernel, args.kernel)
    if text_offset != 0:
        sys.exit("%s: text_offset is not 0" % args.kernel)
    if args.monitor_size % 0x200000 != 0:
        sys.exit("monitor size must be a multiple of 2 MB")
    if len(monitor) > args.monitor_size:
        sys.exit("%s: larger than the monitor size" % args.monitor)

    out = bytearray(monitor.ljust(args.monitor_size, b"\0"))
    struct.pack_into("<Q", out, 16,
                     args.monitor_size + max(image_size, len(kernel)))
    out += kernel
    with open(args.output, "wb") as f:
        f.write(out)
    print("%s: monitor %d bytes, kernel %d bytes (image_size 0x%x), total %d"
          % (args.output, len(monitor), len(kernel), image_size, len(out)))


if __name__ == "__main__":
    main()
