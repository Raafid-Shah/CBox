#!/usr/bin/env bash
set -euo pipefail

CBOX_BIN="${1:-./cbox}"
ROOTFS="${2:-./rootfs}"
BENCH_BIN="${3:-./bench_clock}"
ITERATIONS="${ITERATIONS:-100}"

if [ "$(id -u)" -ne 0 ]; then
    echo "tests/bench_startup.sh must run as root (try: sudo make bench)" >&2
    exit 1
fi

if [ ! -d "$ROOTFS/bin" ]; then
    echo "Rootfs not found at '$ROOTFS'. Run ./scripts/fetch_rootfs.sh first." >&2
    exit 1
fi

if [ ! -x "$BENCH_BIN" ]; then
    cc -Wall -Wextra -Werror -std=c11 -O2 -D_GNU_SOURCE tests/bench_clock.c -o "$BENCH_BIN"
fi

echo "Benchmarking cbox cold-start latency (${ITERATIONS} sequential runs)..."
"$BENCH_BIN" "$ITERATIONS" "$CBOX_BIN" run --rootfs "$ROOTFS" /bin/true

if command -v docker >/dev/null 2>&1 && docker info >/dev/null 2>&1; then
    echo "Benchmarking docker run --rm alpine /bin/true (20 runs)..."
    docker pull -q alpine >/dev/null
    "$BENCH_BIN" 20 docker run --rm alpine /bin/true
else
    echo "Docker daemon not active; skipping Docker baseline comparison."
fi
