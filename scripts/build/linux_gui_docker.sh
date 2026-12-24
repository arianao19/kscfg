#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Build kscfg-cli + kscfg-gui (FLTK 1.4.5, X11, static) inside Docker and smoke-run the GUI
# under Xvfb. Sources go in as a tar on stdin and artifacts come back as a tar on stdout,
# because Docker Desktop cannot bind-mount every host path.
# Usage: scripts/build/linux_gui_docker.sh [image] [outdir]
#   image  default debian:trixie (native arch of the Docker host)
#   outdir default build/linux-gui
# Outputs: <outdir>/kscfg-gui, kscfg-cli, screenshot-<model>.png, smoke.log
set -eu

FLTK_VER=1.4.5
FLTK_SHA=7715e69ce081fa9ce6da48bb0dd3b07a4cf2cf937813814c04272f36fff593ea

inside() {
  # Progress goes to stderr; stdout is reserved for the artifact tar.
  exec 3>&1 1>&2
  export DEBIAN_FRONTEND=noninteractive
  apt-get update -qq
  apt-get install -y -qq --no-install-recommends build-essential cmake ninja-build curl ca-certificates pkg-config libdbus-1-dev \
    pkg-config libx11-dev libxext-dev libxft-dev libxinerama-dev libxcursor-dev libxrender-dev \
    libxfixes-dev libfontconfig-dev xvfb x11-apps imagemagick fonts-dejavu-core procps >/dev/null
  cd /deps
  curl -fsSL --retry 3 -o fltk.tgz "https://github.com/fltk/fltk/archive/refs/tags/release-$FLTK_VER.tar.gz"
  echo "$FLTK_SHA  fltk.tgz" | sha256sum -c -
  tar xzf fltk.tgz
  cmake -S "fltk-release-$FLTK_VER" -B fltk-build -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DFLTK_BUILD_TEST=OFF -DFLTK_BUILD_EXAMPLES=OFF -DFLTK_BUILD_FLUID=OFF -DFLTK_BUILD_FLTK_OPTIONS=OFF \
    -DFLTK_BUILD_GL=OFF -DFLTK_BACKEND_WAYLAND=OFF -DFLTK_BACKEND_X11=ON -DFLTK_BUILD_SHARED_LIBS=OFF \
    -DFLTK_USE_PANGO=OFF -DFLTK_GRAPHICS_CAIRO=OFF \
    -DFLTK_USE_SYSTEM_LIBPNG=OFF -DFLTK_USE_SYSTEM_LIBJPEG=OFF -DFLTK_USE_SYSTEM_ZLIB=OFF >/dev/null
  cmake --build fltk-build -j"$(nproc)" >/dev/null
  src="/deps/fltk-release-$FLTK_VER"; bld=/deps/fltk-build

  cd /w
  # CLI + core objects use the Makefile flags verbatim (c++03, -Werror).
  make -j"$(nproc)" cli
  # GUI link mirrors the Makefile gui target, with X11 libs instead of macOS frameworks.
  core_obj="$(ls build/core/*.o build/platform/*/*.o)"
  # shellcheck disable=SC2086
  g++ -DKSCFG_HAVE_BLE -std=c++11 -O2 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wconversion \
    -isystem "$src" -isystem "$bld" -I. -Icore app/gui_main.cpp $core_obj -o build/kscfg-gui \
    $(for l in images png jpeg z; do [ -f "$bld/lib/libfltk_$l.a" ] && echo "$bld/lib/libfltk_$l.a"; done) \
    "$bld/lib/libfltk.a" -lXinerama -lXcursor -lXfixes -lXft -lfontconfig -lXrender -lXext -lX11 \
    $(pkg-config --libs dbus-1) -ldl -lpthread -lm

  mkdir -p /out
  {
    echo "image: $(. /etc/os-release; echo "$PRETTY_NAME") $(uname -m)"
    echo "compiler: $(g++ --version | head -1)"
    echo "fltk: $FLTK_VER (sha256 ok)"
    echo "ldd kscfg-gui:"; ldd build/kscfg-gui | sed 's/^/  /'
    echo "cli presets:"; ./build/kscfg-cli presets 2>&1 | head -5 | sed 's/^/  /'
  } >/out/smoke.log

  # Emulated v-Drives from test fixtures (folder name = volume label); no hardware involved.
  app=/tmp/emu/app
  mkdir -p "$app"
  dev=/tmp/emu/ADV360
  mkdir -p "$dev/layouts" "$dev/lighting" "$dev/settings"
  for i in 1 2 3 4 5 6 7 8 9; do
    cp tests/fixtures/adv360/layout1.txt "$dev/layouts/layout$i.txt"
    cp tests/fixtures/adv360/led1.txt "$dev/lighting/led$i.txt"
  done
  cp tests/fixtures/adv360/settings.txt "$dev/settings/settings.txt"
  cp -R tests/fixtures/freestyle-edge "/tmp/emu/FS EDGE"
  cp -R tests/fixtures/freestyle-pro "/tmp/emu/FS PRO"
  cp -R tests/fixtures/freestyle-edge-rgb "/tmp/emu/FS EDGE RGB"
  cp -R tests/fixtures/tko "/tmp/emu/TKO"
  cp -R tests/fixtures/advantage2 "/tmp/emu/ADVANTAGE2"
  cp -R tests/fixtures/savant-elite2 "/tmp/emu/SE2"

  Xvfb :99 -screen 0 1280x860x24 -nolisten tcp >/tmp/xvfb.log 2>&1 &
  xpid=$!
  sleep 1
  fail=0
  for name in ADV360 "FS EDGE" "FS PRO" "FS EDGE RGB" TKO ADVANTAGE2 SE2; do
    shot=$(echo "$name" | tr 'A-Z ' 'a-z-')
    DISPLAY=:99 ./build/kscfg-gui --source "/tmp/emu/$name" --app-data "$app" >/tmp/gui.log 2>&1 &
    gpid=$!
    sleep 3
    if kill -0 "$gpid" 2>/dev/null; then alive=yes; else alive=no; fail=1; fi
    DISPLAY=:99 xwd -root -silent >/tmp/shot.xwd || true
    if command -v magick >/dev/null; then magick xwd:/tmp/shot.xwd "/out/screenshot-$shot.png"
    else convert xwd:/tmp/shot.xwd "/out/screenshot-$shot.png"; fi
    kill "$gpid" 2>/dev/null || true
    rc=0; wait "$gpid" 2>/dev/null || rc=$?
    {
      echo "[$name] gui alive after 3s: $alive (exit after SIGTERM: $rc)"
      echo "gui output:"; sed 's/^/  /' /tmp/gui.log
    } >>/out/smoke.log
  done
  kill "$xpid" 2>/dev/null || true
  cp build/kscfg-gui build/kscfg-cli /out/
  cat /out/smoke.log
  [ "$fail" = 0 ] || { echo "SMOKE FAIL: GUI exited early" ; exit 1; }
  tar cf - -C /out . >&3
}

if [ "${1:-}" = "--inside" ]; then inside; exit 0; fi

root="$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)"
image="${1:-debian:trixie}"
out="${2:-$root/build/linux-gui}"
mkdir -p "$out"
tmp="$out/.artifacts.tar"
cd "$root"
# Explicit list: bsdtar --exclude is unanchored, so "--exclude ./build" would also drop scripts/build.
COPYFILE_DISABLE=1 tar cf - Makefile app core platform tests scripts data |
  docker run --rm -i "$image" sh -c \
    'mkdir -p /w /deps && tar xf - -C /w && FLTK_VER='"$FLTK_VER"' sh /w/scripts/build/linux_gui_docker.sh --inside' \
  >"$tmp"
tar xf "$tmp" -C "$out"
rm -f "$tmp"
echo "artifacts in $out:"
ls -l "$out"
