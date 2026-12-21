#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Generate a deterministic checksum manifest of source and available build artifacts.
set -eu
root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
cd "$root"
out="${1:-dist/MANIFEST.txt}"
mkdir -p "$(dirname "$out")"
{
  echo "# kscfg release manifest"
  echo "# generated: reproducible source/artifact audit; toolchains recorded below"
  echo "uname: $(uname -srm)"
  if command -v clang++ >/dev/null 2>&1; then echo "clang: $(clang++ --version | head -1)"; fi
  if command -v c++ >/dev/null 2>&1; then echo "cxx: $(c++ --version | head -1)"; fi
  if [ -x build/kscfg-cli ]; then
    echo "build/kscfg-cli: $(shasum -a 256 build/kscfg-cli | awk '{print $1}')"
  fi
  if [ -x build/kscfg-tui ]; then
    echo "build/kscfg-tui: $(shasum -a 256 build/kscfg-tui | awk '{print $1}')"
  fi
  if [ -x build/kscfg-gui ]; then
    echo "build/kscfg-gui: $(shasum -a 256 build/kscfg-gui | awk '{print $1}')"
  fi
  echo "# source files (sha256)"
  find compat core platform app tests scripts data docs fuzz -type f \
    -not -path '*/.git/*' -not -name '*.o' -not -name '*.d' | LC_ALL=C sort | \
    while IFS= read -r f; do
      echo "$(shasum -a 256 "$f" | awk '{print $1}')  $f"
    done
} > "$out"
echo "wrote $out"
