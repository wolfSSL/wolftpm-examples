#!/bin/bash
# rpi-try.sh - one-shot test boot of an EL2 monitor image on a CM5 or CM4
#
#   RPI_HOST=user@host [RPI_PLATFORM=cm5|cm4] rpi-try.sh <image> <overlay.dtbo>
#
# Run from a build host against a board that is up in Raspberry Pi OS and
# reachable over ssh with passwordless sudo. The image and the overlay are
# copied to the boot partition and named by tryboot.txt, which is the board's
# config.txt plus the monitor settings; config.txt itself is not changed, so
# the next reset boots the normal Linux. RPI_CMDLINE names an alternative
# cmdline file already on the boot partition. RPI_NVFILE names the sealed
# NV image listed after the initramfs (default fwtpm-nv.bin, empty for none).
# RPI_OVERLAY_ARGS adds overlay parameters, for example ",headless,nowifi";
# RPI_CONFIG adds config.txt lines, for example "otg_mode=0".
#
# Copyright (C) 2006-2026 wolfSSL Inc. GPLv3+ (see source headers).
set -u
H=${RPI_HOST:?set RPI_HOST=user@host}
IMG=${1:?usage: rpi-try.sh <image> <overlay.dtbo>}
DTBO=${2:?usage: rpi-try.sh <image> <overlay.dtbo>}
P=${RPI_PLATFORM:-cm5}
case $P in
    cm5) INITRAMFS=${RPI_INITRAMFS:-initramfs_2712} ;;
    cm4) INITRAMFS=${RPI_INITRAMFS:-initramfs8} ;;
    *)   echo "unknown RPI_PLATFORM=$P"; exit 1 ;;
esac
# The monitor's sealed NV image follows the initramfs. The file must exist:
# the firmware drops the whole initramfs line when one file is missing. An
# empty file means no TPM state yet.
NVFILE=${RPI_NVFILE-fwtpm-nv.bin}
[ -n "$NVFILE" ] && INITRAMFS="$INITRAMFS,$NVFILE"
LIMIT=${LIMIT:-180}
SSH="ssh -o BatchMode=yes -o ConnectTimeout=4 $H"
IP=${H#*@}

EXTRA="kernel=fwtpm-$P.img
kernel_address=0x200000
os_check=0
auto_initramfs=0
initramfs $INITRAMFS followkernel
dtoverlay=fwtpm-$P${RPI_OVERLAY_ARGS:-}
uart_2ndstage=1"
[ -n "${RPI_CONFIG:-}" ] && EXTRA="$EXTRA
$RPI_CONFIG"
[ -n "${RPI_CMDLINE:-}" ] && EXTRA="$EXTRA
cmdline=$RPI_CMDLINE"

scp -q -o BatchMode=yes "$IMG" "$H:fwtpm-$P.img" || exit 1
scp -q -o BatchMode=yes "$DTBO" "$H:fwtpm-$P.dtbo" || exit 1
$SSH "{ [ -z '$NVFILE' ] || [ -e '/boot/firmware/$NVFILE' ] ||
        sudo touch '/boot/firmware/$NVFILE'; } &&
    sudo cp fwtpm-$P.img /boot/firmware/fwtpm-$P.img &&
    sudo cp fwtpm-$P.dtbo /boot/firmware/overlays/fwtpm-$P.dtbo &&
    { cat /boot/firmware/config.txt; printf '[all]\n%s\n' '$EXTRA'; } |
        sudo tee /boot/firmware/tryboot.txt >/dev/null &&
    sync && sudo reboot '0 tryboot'" || true

t0=$(date +%s)
while ping -c1 -W1 "$IP" >/dev/null 2>&1; do
    sleep 0.5
    [ $(( $(date +%s) - t0 )) -gt 60 ] && { echo "never went down"; exit 2; }
done
td=$(date +%s)
while ! $SSH true 2>/dev/null; do
    sleep 1
    [ $(( $(date +%s) - t0 )) -gt "$LIMIT" ] && {
        echo "down after $((td - t0)) s, not back within $LIMIT s"; exit 3; }
done
tu=$(date +%s)
echo "down after $((td - t0)) s, outage $((tu - td)) s"
$SSH 'printf "tryboot="; od -An -tx1 /proc/device-tree/chosen/bootloader/tryboot;
      dmesg | grep -E "CPU: All CPU|smp: Brought up"'
