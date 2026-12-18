#!/usr/bin/env bash
set -euo pipefail

CBOX_BIN="${1:-./cbox}"
ROOTFS="${2:-./rootfs}"

if [ "$(id -u)" -ne 0 ]; then
    echo "tests/test_isolation.sh must run as root (try: sudo make test-integration)" >&2
    exit 1
fi

if [ ! -d "$ROOTFS/bin" ]; then
    echo "Rootfs not found at '$ROOTFS'. Run ./scripts/fetch_rootfs.sh first." >&2
    exit 1
fi

# Build static OOM test helper inside rootfs for Test 3.
mkdir -p "${ROOTFS}/usr/local/bin"
cc -Wall -Wextra -Werror -O2 -static tests/oom_test.c -o "${ROOTFS}/usr/local/bin/oom_test"

echo "[Test 1] Hostname isolation..."
HOST_HOSTNAME="$(hostname)"
CBOX_HOSTNAME="$("$CBOX_BIN" run --rootfs "$ROOTFS" --hostname cbox-iso-test /bin/hostname)"
if [ "$CBOX_HOSTNAME" != "cbox-iso-test" ] || [ "$CBOX_HOSTNAME" = "$HOST_HOSTNAME" ]; then
    echo "FAIL: expected 'cbox-iso-test' != '$HOST_HOSTNAME', got '$CBOX_HOSTNAME'" >&2
    exit 1
fi
echo "  PASS (container hostname=$CBOX_HOSTNAME, host=$HOST_HOSTNAME)"

echo "[Test 2] PID 1 & /proc namespace isolation..."
PID_OUT="$("$CBOX_BIN" run --rootfs "$ROOTFS" /bin/sh -c 'echo $$')"
if [ "$PID_OUT" != "1" ]; then
    echo "FAIL: expected PID 1 inside container, got '$PID_OUT'" >&2
    exit 1
fi
PS_LINES="$("$CBOX_BIN" run --rootfs "$ROOTFS" /bin/sh -c 'ps -o pid= | wc -l')"
if [ "$PS_LINES" -gt 4 ]; then
    echo "FAIL: expected isolated /proc with <=4 lines, got $PS_LINES" >&2
    exit 1
fi
echo "  PASS (container PID=1, /proc process count=$PS_LINES)"

echo "[Test 3] Memory limit (64M) triggers kernel OOM kill (exit 137)..."
set +e
"$CBOX_BIN" run --rootfs "$ROOTFS" --memory 64M /usr/local/bin/oom_test
OOM_RC=$?
set -e
if [ "$OOM_RC" -ne 137 ]; then
    echo "FAIL: expected exit code 137 (128+SIGKILL), got $OOM_RC" >&2
    exit 1
fi
echo "  PASS (exit code=137)"

echo "[Test 4] Clean cgroup teardown..."
LEFTOVER="$(find /sys/fs/cgroup/cbox -maxdepth 1 -name 'cbox_*' 2>/dev/null || true)"
if [ -n "$LEFTOVER" ]; then
    echo "FAIL: stale cgroup directories remain: $LEFTOVER" >&2
    exit 1
fi
echo "  PASS (no stale cgroup directories)"

echo "All cbox integration tests passed!"
