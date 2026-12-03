#!/usr/bin/env bash
set -euo pipefail

# Run as root so the extracted filesystem preserves its Unix ownership.
if [[ $EUID -ne 0 ]]; then
    echo "Run with sudo: sudo bash scripts/download_alpine.sh" >&2
    exit 1
fi

repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
version=3.24.4
arch=$(uname -m)
case "$arch" in
    x86_64|aarch64) ;;
    *) echo "Unsupported architecture: $arch" >&2; exit 1 ;;
esac
archive="alpine-minirootfs-${version}-${arch}.tar.gz"
url="https://dl-cdn.alpinelinux.org/alpine/v3.24/releases/${arch}"
dest="$repo/rootfs/alpine"

if [[ -e "$dest" || -L "$dest" ]]; then
    if [[ -d "$dest" && -f "$dest/.bankai-alpine-version" ]] &&
       [[ $(cat "$dest/.bankai-alpine-version") == "$version-$arch" ]] &&
       [[ -f "$dest/etc/alpine-release" ]]; then
        echo "Alpine already installed: $dest"
        exit 0
    fi
    echo "Rootfs already exists at $dest; move it aside before reinstalling." >&2
    exit 1
fi

mkdir -p "$repo/rootfs"
work=$(mktemp -d "$repo/rootfs/.download.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT

cd "$work"
curl --fail --location --retry 3 --proto '=https' -o "$archive" "$url/$archive"
curl --fail --location --retry 3 --proto '=https' -o "$archive.sha256" "$url/$archive.sha256"
sha256sum --check "$archive.sha256"
mkdir image
tar --extract --gzip --file="$archive" --directory=image --numeric-owner --same-permissions
mkdir -p image/proc image/dev
printf '%s\n' "$version-$arch" > image/.bankai-alpine-version
chmod 0755 image
mv -T -- image "$dest"
echo "Alpine rootfs ready: $dest"
