#!/usr/bin/env bash
set -euo pipefail

ROOTFS_DIR="${1:-./rootfs}"
ALPINE_SERIES="v3.20"
ALPINE_VERSION="3.20.3"

ARCH="$(uname -m)"
case "$ARCH" in
    x86_64|amd64)
        ALPINE_ARCH="x86_64"
        ;;
    aarch64|arm64)
        ALPINE_ARCH="aarch64"
        ;;
    *)
        echo "Unsupported architecture: $ARCH" >&2
        exit 1
        ;;
esac

TARBALL="alpine-minirootfs-${ALPINE_VERSION}-${ALPINE_ARCH}.tar.gz"
BASE_URL="https://dl-cdn.alpinelinux.org/alpine/${ALPINE_SERIES}/releases/${ALPINE_ARCH}"
TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

echo "Downloading ${TARBALL}..."
curl -fsSL "${BASE_URL}/${TARBALL}" -o "${TMP_DIR}/${TARBALL}"
curl -fsSL "${BASE_URL}/${TARBALL}.sha256" -o "${TMP_DIR}/${TARBALL}.sha256"

(
    cd "$TMP_DIR"
    if command -v sha256sum >/dev/null 2>&1; then
        sha256sum -c "${TARBALL}.sha256"
    elif command -v shasum >/dev/null 2>&1; then
        shasum -a 256 -c "${TARBALL}.sha256"
    fi
)

rm -rf "$ROOTFS_DIR"
mkdir -p "$ROOTFS_DIR"
tar -xzf "${TMP_DIR}/${TARBALL}" -C "$ROOTFS_DIR"

echo "Alpine ${ALPINE_VERSION} (${ALPINE_ARCH}) rootfs ready at: ${ROOTFS_DIR}"
