#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-3-Clause
#
# Builds the notch and packs staged-rootfs into a .deb under dist/. It writes
# nothing outside the repository and installs nothing: the package is an
# artifact to look at, and packaging/install.sh is what would place it.
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(dirname "$here")"
staged="$repo/staged-rootfs"
build="${ISLE_NOTCH_BUILD:-$repo/build}"
dist="$repo/dist"

if [[ ! -d "$staged" ]]; then
    echo "build-deb: no staged tree at $staged" >&2
    exit 1
fi

cmake -S "$repo" -B "$build" -G Ninja > /dev/null
ninja -C "$build" isle-notch isle-notch-settings

version="$(sed -n 's/^ *VERSION \([0-9][0-9.]*\).*/\1/p' "$repo/CMakeLists.txt" | head -1)"
arch="$(dpkg --print-architecture)"
if [[ -z "$version" ]]; then
    echo "build-deb: cannot read the version out of CMakeLists.txt" >&2
    exit 1
fi

# The staged tree is what ships, so the built binaries go into it rather than
# straight into the package: the same files are then visible to a reader, to
# install.sh and to dpkg-deb.
for program in isle-notch isle-notch-settings; do
    install -Dm755 "$build/$program" "$staged/usr/bin/$program"
    command -v strip > /dev/null && strip --strip-unneeded "$staged/usr/bin/$program" || true
done

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
cp -a "$staged" "$work/root"

# Where to look for releases belongs to whoever builds the island, so it goes into the
# packaged defaults here rather than into anyone's settings file. The staged tree in
# the repository keeps its empty value: a reader should not find somebody else's
# repository name committed to it.
repo="${ISLE_NOTCH_REPO:-}"
if [[ -n "$repo" ]]; then
    if [[ ! "$repo" =~ ^[A-Za-z0-9._-]+/[A-Za-z0-9._-]+$ ]]; then
        echo "build-deb: ISLE_NOTCH_REPO wants owner/name, got '$repo'" >&2
        exit 1
    fi
    sed -i "s|^updateRepo=.*|updateRepo=$repo|" \
        "$work/root/usr/share/cutefish/isle-notch/defaults.conf"
    echo "build-deb: the island will check $repo for releases"
fi

size="$(du -sk "$work/root" | cut -f1)"
mkdir -p "$work/root/DEBIAN"
sed -e "s/@VERSION@/$version/" -e "s/@ARCH@/$arch/" -e "s/@SIZE@/$size/" \
    "$here/control.template" > "$work/root/DEBIAN/control"

mkdir -p "$dist"
out="$dist/cutefish-isle-notch_${version}_${arch}.deb"
rm -f "$out"
dpkg-deb --root-owner-group --build "$work/root" "$out" > /dev/null

echo "build-deb: $out"
dpkg-deb --info "$out" | sed -n '1,20p'
dpkg-deb --contents "$out" | awk '{print $6, $7, $8}' | tail -n +2
