#!/usr/bin/env bash
# Configure, build and test the host project: normal, sanitizer and clang builds.
# Usage: tools/check.sh [build-root]   (default: build)
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
out="${1:-$root/build}"

run() {
    local name="$1"; shift
    echo "=== $name ==="
    cmake -S "$root" -B "$out/$name" -G Ninja "$@"
    cmake --build "$out/$name"
    ctest --test-dir "$out/$name" --output-on-failure
}

run gcc
run gcc-sanitize -DHALTER_SANITIZE=ON
if command -v clang >/dev/null; then
    CC=clang run clang
    CC=clang run clang-fuzz -DHALTER_FUZZ=ON
else
    echo "clang not found: clang builds NOT RUN"
fi
echo "=== all checks passed ==="
