#!/usr/bin/env bash
# Flash the HALTER UF2 image to the nice!nano-compatible board.
# If the HALTER app is running, a 1200-baud open of its console requests the
# UF2 bootloader (engineering builds). Otherwise double-tap reset by hand.
# Usage: tools/flash_fw.sh [uf2] [tty]
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
uf2="${1:-$root/build/fw/zephyr/zephyr.uf2}"
tty="${2:-$(ls /dev/ttyACM* 2>/dev/null | tail -n1)}"
tty="${tty:-/dev/ttyACM0}"

find_drive() { findmnt -rn -o TARGET -S LABEL=NICENANO 2>/dev/null | head -n1; }

drive="$(find_drive || true)"
if [ -z "$drive" ] && [ -e "$tty" ]; then
    echo "requesting bootloader via 1200-baud touch on $tty"
    python3 -I -c "import serial,sys; s=serial.Serial(sys.argv[1],1200); s.dtr=True; s.close()" "$tty" || true
fi
for _ in $(seq 1 60); do
    drive="$(find_drive || true)"
    [ -n "$drive" ] && break
    # Present but not auto-mounted: mount it as the desktop would (user-level udisks).
    dev="$(lsblk -rn -o NAME,LABEL | awk '$2=="NICENANO"{print "/dev/"$1; exit}')"
    if [ -n "$dev" ] && command -v udisksctl >/dev/null; then
        udisksctl mount -b "$dev" >/dev/null 2>&1 || true
    fi
    sleep 0.5
done
if [ -z "$drive" ]; then
    echo "NICENANO drive not found: double-tap reset and run again" >&2
    exit 1
fi
echo "bootloader: $(head -n1 "$drive/INFO_UF2.TXT")"
cp "$uf2" "$drive/" && sync
echo "copied $(basename "$uf2"); waiting for app"
for _ in $(seq 1 40); do
    app_tty="$(ls /dev/ttyACM* 2>/dev/null | tail -n1)"
    if [ -n "$app_tty" ] && [ -z "$(find_drive || true)" ]; then
        echo "app enumerated on $app_tty"
        exit 0
    fi
    sleep 0.5
done
echo "app did not enumerate" >&2
exit 1
