#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Stage a reproducible source release for Linux/BSD (and any Tier 1 POSIX target) with
# license and third-party notices; no network or runtime downloads are needed to build.
set -eu
root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
cd "$root"
mkdir -p dist
name="kscfg-0.2.0-source"
rm -rf "dist/$name"
mkdir -p "dist/$name"
cp LICENSE THIRD_PARTY.md README.md Makefile "dist/$name/"
for d in compat core platform app tests scripts data docs fuzz; do
  [ -d "$d" ] || continue
  mkdir -p "dist/$name/$d"
  (cd "$d" && tar -cf - .) | (cd "dist/$name/$d" && tar -xf -)
done
for f in LICENSE THIRD_PARTY.md README.md; do
  [ -s "dist/$name/$f" ] || { echo "missing notice: $f" >&2; exit 1; }
done
rm -f "dist/$name.tar.gz"
tar -czf "dist/$name.tar.gz" -C dist "$name"
echo "source release: dist/$name.tar.gz"
