#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Build and stage the macOS Universal release bundle + CLI/TUI archive and verify no
# non-system runtime library dependency or missing notices. Legacy targets are packaged by
# their own build scripts and recorded in docs/RELEASE.md.
set -eu
root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
cd "$root"
make -j4 cli tui gui
X86_64_GUI_BIN="${X86_64_GUI_BIN:-}" scripts/package_macos.sh
stage="$root/dist/kscfg-0.2.0-macos-universal"
rm -rf "$stage"
mkdir -p "$stage/bin" "$stage/licenses"
cp -R dist/Kscfg.app "$stage/Kscfg.app"
cp build/kscfg-cli build/kscfg-tui "$stage/bin/"
cp LICENSE "$stage/licenses/LICENSE"
cp THIRD_PARTY.md "$stage/licenses/THIRD_PARTY.md"
cp README.md docs/USER-GUIDE.md docs/ACCESSIBILITY.md docs/SAFETY-CASE.md "$stage/"
# Verify licenses/notices are present in the staged bundle.
for f in Kscfg.app/Contents/Resources/LICENSE Kscfg.app/Contents/Resources/THIRD_PARTY.md \
         licenses/LICENSE licenses/THIRD_PARTY.md; do
  [ -s "$stage/$f" ] || { echo "missing notice: $stage/$f" >&2; exit 1; }
done
# Verify runtime dependencies are system-only (no bundled/third-party dylibs, no network libs).
for bin in dist/Kscfg.app/Contents/MacOS/Kscfg build/kscfg-cli build/kscfg-tui; do
  otool -L "$bin" | awk 'NR>1 {print $1}' | while IFS= read -r dep; do
    case "$dep" in
      "$bin"|/usr/lib/*|/System/Library/*) ;;
      *) echo "unexpected runtime dependency: $bin -> $dep" >&2; exit 1 ;;
    esac
  done
done
# CLI/TUI are static of project code but link system libc/libstdc++; no network calls are linked.
if command -v zip >/dev/null 2>&1; then
  rm -f dist/kscfg-0.2.0-macos-universal.zip
  (cd dist && zip -qr kscfg-0.2.0-macos-universal.zip kscfg-0.2.0-macos-universal)
  echo "archive: dist/kscfg-0.2.0-macos-universal.zip"
fi
echo "staged: $stage"
