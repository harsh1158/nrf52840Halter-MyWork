#!/usr/bin/env bash
# Build the HALTER Zephyr app with the NCS v3.2.2 toolchain.
# Usage: tools/build_fw.sh [build-dir] [extra CMake args, e.g. -DCONFIG_HALTER_NAND_BENCH=y]
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
out="$(realpath -m "${1:-$root/build/fw}")"
shift || true
board="promicro_nrf52840/nrf52840/uf2"
cd "$HOME/ncs/v3.2.2"
nrfutil sdk-manager toolchain launch --ncs-version v3.2.2 -- \
    west build -p auto -b "$board" -d "$out" "$root/firmware" --no-sysbuild -- "$@"
echo "UF2 image: $out/zephyr/zephyr.uf2"
