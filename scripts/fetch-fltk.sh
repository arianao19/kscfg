#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Fetch and build a pinned FLTK source release. No network at app runtime; this is build-time only.
# Usage: scripts/fetch-fltk.sh [version] [dest]
# Versions pinned here (SHA-256 of GitHub source tarball):
#   1.4.5  7715e69ce081fa9ce6da48bb0dd3b07a4cf2cf937813814c04272f36fff593ea
#   1.3.11 2378a965971eaa7325decc7b48deef9ab666c7fdb4c244fcd95fce0ecdddc6c3
set -eu

version="${1:-1.4.5}"
root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
dest="${2:-$root/third_party}"

case "$version" in
  1.4.5) sha="7715e69ce081fa9ce6da48bb0dd3b07a4cf2cf937813814c04272f36fff593ea" ;;
  1.3.11) sha="2378a965971eaa7325decc7b48deef9ab666c7fdb4c244fcd95fce0ecdddc6c3" ;;
  *) echo "unpinned FLTK version: $version" >&2; exit 2 ;;
esac

mkdir -p "$dest"
tarball="$dest/fltk-$version.tar.gz"
url="https://github.com/fltk/fltk/archive/refs/tags/release-$version.tar.gz"

if [ ! -f "$tarball" ]; then
  echo "fetching $url"
  curl -fL --retry 3 -o "$tarball.part" "$url"
  mv "$tarball.part" "$tarball"
fi

actual="$(shasum -a 256 "$tarball" | awk '{print $1}')"
if [ "$actual" != "$sha" ]; then
  echo "FLTK $version hash mismatch: got $actual want $sha" >&2
  exit 1
fi

src="$dest/fltk-release-$version"
if [ ! -d "$src" ]; then
  tar -xzf "$tarball" -C "$dest"
fi

build="$dest/fltk-$version-build"
if [ ! -f "$build/lib/libfltk.a" ]; then
  cmake -S "$src" -B "$build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DFLTK_BUILD_TEST=OFF \
    -DFLTK_BUILD_EXAMPLES=OFF \
    -DFLTK_BUILD_FLUID=OFF \
    -DFLTK_BUILD_FLTK_GL=OFF \
    -DFLTK_BACKEND_WAYLAND=OFF
  cmake --build "$build" -j 8
fi

echo "FLTK_SRC=$src"
echo "FLTK_BUILD=$build"
