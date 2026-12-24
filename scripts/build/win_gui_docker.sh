#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Cross-build kscfg-cli/tui/gui .exe for Windows XP (i686, _WIN32_WINNT=0x0501) and Windows 7+ x64
# (x86_64, 0x0601) with MinGW-w64 + static FLTK 1.3.11 inside Docker, then optionally smoke-run
# them under Wine (+Xvfb for the GUI) in a linux/amd64 container.
# Sources go in as a tar on stdin, artifacts come back as a tar on stdout (no bind mounts).
# Usage: scripts/build/win_gui_docker.sh [--no-wine | --wine-only]
# Outputs: build/win32-xp/*.exe, build/win64/*.exe, build.log, and with Wine: wine.log, gui-wine.png
set -eu

FLTK_VER=1.3.11
FLTK_SHA=2378a965971eaa7325decc7b48deef9ab666c7fdb4c244fcd95fce0ecdddc6c3
BUILD_IMAGE="${BUILD_IMAGE:-debian:trixie}"
WINE_IMAGE="${WINE_IMAGE:-debian:trixie}"

# APIs absent from Windows XP SP3 kernel32/msvcrt that MinGW runtimes are known to pull in.
NON_XP_APIS='GetTickCount64|InitializeSRWLock|AcquireSRWLock|ReleaseSRWLock|InitializeConditionVariable|SleepConditionVariable|WakeConditionVariable|WakeAllConditionVariable|InitOnceExecuteOnce|InitOnceBeginInitialize|FlsAlloc|FlsGetValue|FlsSetValue|FlsFree|GetSystemTimePreciseAsFileTime|GetFileInformationByHandleEx|SetFileInformationByHandle|GetFinalPathNameByHandle|CreateSymbolicLink|InitializeCriticalSectionEx|CancelIoEx|CompareStringEx|LCMapStringEx|GetLocaleInfoEx|GetUserDefaultLocaleName|_vsnprintf_s|_snprintf_s|sprintf_s|strcpy_s|strcat_s|memcpy_s|_wfopen_s|fopen_s|_localtime64_s|_gmtime64_s|_mkgmtime64'

build_fltk() { # triplet compiler-suffix
  cmake -S "/deps/fltk-release-$FLTK_VER" -B "/deps/fltk-$1" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_SYSTEM_NAME=Windows \
    -DCMAKE_C_COMPILER="$1-gcc$2" -DCMAKE_CXX_COMPILER="$1-g++$2" -DCMAKE_RC_COMPILER="$1-windres" \
    -DCMAKE_FIND_ROOT_PATH="/usr/$1" -DCMAKE_FIND_ROOT_PATH_MODE_PROGRAM=NEVER \
    -DCMAKE_FIND_ROOT_PATH_MODE_LIBRARY=ONLY -DCMAKE_FIND_ROOT_PATH_MODE_INCLUDE=ONLY \
    -DOPTION_BUILD_SHARED_LIBS=OFF -DFLTK_BUILD_TEST=OFF -DFLTK_BUILD_EXAMPLES=OFF \
    -DFLTK_BUILD_FLUID=OFF -DOPTION_BUILD_FLUID=OFF -DFLTK_BUILD_GL=OFF -DOPTION_USE_GL=OFF \
    -DOPTION_USE_SYSTEM_LIBJPEG=OFF -DOPTION_USE_SYSTEM_LIBPNG=OFF -DOPTION_USE_SYSTEM_ZLIB=OFF \
    >/dev/null
  cmake --build "/deps/fltk-$1" -j"$(nproc)" --target fltk fltk_images fltk_png fltk_jpeg fltk_z >/dev/null
}

pe_report() { # exe triplet
  echo "== $(basename "$1") ($2) $(stat -c %s "$1") bytes"
  "$2-objdump" -p "$1" | grep -E 'MajorOSystemVersion|MinorOSystemVersion|MajorSubsystemVersion|MinorSubsystemVersion|^Subsystem' | sed 's/^/  /'
  echo "  DLLs: $("$2-objdump" -p "$1" | awk '/DLL Name:/{print $3}' | sort -u | tr '\n' ' ')"
  bad="$("$2-objdump" -p "$1" | grep -oE "\b($NON_XP_APIS)\b" | sort -u | tr '\n' ' ' || true)"
  echo "  non-XP imports (heuristic list): ${bad:-none}"
}

inside_build() {
  exec 3>&1 1>&2
  export DEBIAN_FRONTEND=noninteractive
  apt-get update -qq
  apt-get install -y -qq --no-install-recommends g++-mingw-w64-i686 g++-mingw-w64-x86-64 \
    binutils-mingw-w64 cmake ninja-build curl ca-certificates make >/dev/null
  cd /deps
  curl -fsSL --retry 3 -o fltk.tgz "https://github.com/fltk/fltk/archive/refs/tags/release-$FLTK_VER.tar.gz"
  echo "$FLTK_SHA  fltk.tgz" | sha256sum -c -
  tar xzf fltk.tgz
  # XP needs the -posix toolchain: GCC 13+ libstdc++ in the win32 thread model imports
  # InitializeConditionVariable/WakeConditionVariable (Vista+), so XP refuses to load the .exe.
  # The posix model links libwinpthread statically and keeps XP-era imports only.
  build_fltk i686-w64-mingw32 -posix
  build_fltk x86_64-w64-mingw32 ""

  cd /w
  # XP: run the repo's own script unchanged.
  MINGW_CXX=i686-w64-mingw32-g++-posix FLTK_SRC="/deps/fltk-release-$FLTK_VER" \
    FLTK_BUILD=/deps/fltk-i686-w64-mingw32 sh scripts/build/win32_xp.sh
  # x64: same sources/flags as win32_xp.sh, Windows 7 API level.
  CORE="$(sed -n 's/^CORE="\(.*\)"$/\1/p' scripts/build/win32_xp.sh)"
  FLAGS="$(sed -n 's/^FLAGS="\(.*\)"$/\1/p' scripts/build/win32_xp.sh | sed 's/0x0501/0x0601/g')"
  [ -n "$CORE" ] && [ -n "$FLAGS" ] || { echo "could not read CORE/FLAGS from win32_xp.sh"; exit 1; }
  out=build/win64; mkdir -p "$out"; cxx=x86_64-w64-mingw32-g++; fb=/deps/fltk-x86_64-w64-mingw32
  # shellcheck disable=SC2086
  $cxx $FLAGS $CORE app/cli_main.cpp -o "$out/kscfg-cli.exe" -static -static-libgcc -static-libstdc++ -lsetupapi
  # shellcheck disable=SC2086
  $cxx $FLAGS $CORE app/tui_screen.cpp app/tui_model.cpp app/tui_zmk.cpp app/tui_main.cpp app/tui_term_win.cpp -o "$out/kscfg-tui.exe" -static -static-libgcc -static-libstdc++ -lsetupapi
  # shellcheck disable=SC2086
  $cxx $FLAGS -isystem "/deps/fltk-release-$FLTK_VER" -isystem "$fb" $CORE app/gui_main.cpp \
    -o "$out/kscfg-gui.exe" "$fb/lib/libfltk_images.a" "$fb/lib/libfltk_png.a" \
    "$fb/lib/libfltk_jpeg.a" "$fb/lib/libfltk_z.a" "$fb/lib/libfltk.a" \
    -lole32 -luuid -lcomctl32 -lws2_32 -lgdi32 -lwinspool -lsetupapi -mwindows -static -static-libgcc -static-libstdc++
  for f in data/ui/*/*.png data/ui/*/*.jpg; do mkdir -p "$out/$(dirname "$f")"; cp "$f" "$out/$f"; done

  {
    echo "image: $(. /etc/os-release; echo "$PRETTY_NAME") $(uname -m)"
    echo "i686:   $(i686-w64-mingw32-g++-posix --version | head -1) (posix thread model)"
    echo "x86_64: $(x86_64-w64-mingw32-g++ --version | head -1) (default win32 thread model)"
    echo "mingw-w64 runtime: $(dpkg-query -W -f '${Version}' mingw-w64-common 2>/dev/null || echo unknown)"
    echo "fltk: $FLTK_VER (sha256 ok)"
    for f in build/win32-xp/*.exe; do pe_report "$f" i686-w64-mingw32; done
    for f in build/win64/*.exe; do pe_report "$f" x86_64-w64-mingw32; done
  } >build/build.log
  cat build/build.log
  cp build/build.log build/win32-xp/build.log
  cp build/build.log build/win64/build.log
  tar cf - -C build win32-xp win64 >&3
}

inside_wine() {
  exec 3>&1 1>&2
  export DEBIAN_FRONTEND=noninteractive
  dpkg --add-architecture i386
  apt-get update -qq
  apt-get install -y -qq --no-install-recommends wine wine64 wine32:i386 xvfb x11-apps imagemagick \
    procps ca-certificates >/dev/null
  export WINEDEBUG=-all WINEPREFIX=/tmp/wp HOME=/tmp
  Xvfb :99 -screen 0 1280x800x24 -nolisten tcp >/tmp/xvfb.log 2>&1 &
  export DISPLAY=:99
  sleep 1
  wineboot -i >/dev/null 2>&1 || true
  mkdir -p /tmp/wp/drive_c/tmp
  # Emulated Advantage 360 v-Drive from test fixtures; no hardware involved.
  dev=/tmp/wp/drive_c/emu/ADV360
  mkdir -p "$dev/layouts" "$dev/lighting" "$dev/settings"
  for i in 1 2 3 4 5 6 7 8 9; do
    cp /w/fixtures/layout1.txt "$dev/layouts/layout$i.txt"
    cp /w/fixtures/led1.txt "$dev/lighting/led$i.txt"
  done
  cp /w/fixtures/settings.txt "$dev/settings/settings.txt"
  log=/w/wine.log
  {
    echo "wine image: $(. /etc/os-release; echo "$PRETTY_NAME") $(uname -m)"
    echo "wine: $(wine --version 2>&1)"
  } >"$log"
  for d in win32-xp win64; do
    exe="/w/$d/kscfg-cli.exe"
    for args in "presets" "unlock --app-data C:\\tmp"; do
      printf '%s\n' "--- $d: kscfg-cli.exe $args" >>"$log"
      # shellcheck disable=SC2086
      rc=0; timeout 120 wine "$exe" $args >>"$log" 2>&1 || rc=$?
      echo "[exit $rc]" >>"$log"
    done
    printf '%s\n' "--- $d: kscfg-gui.exe --source C:\emu\ADV360 (Xvfb, 8 s)" >>"$log"
    timeout 60 wine "/w/$d/kscfg-gui.exe" --source 'C:\emu\ADV360' --app-data 'C:\tmp' >>"$log" 2>&1 &
    gpid=$!
    sleep 8
    if kill -0 "$gpid" 2>/dev/null; then alive=yes; else alive=no; fi
    xwd -root -silent >/tmp/shot.xwd 2>/dev/null && \
      { magick xwd:/tmp/shot.xwd "/w/$d/gui-wine.png" 2>/dev/null || convert xwd:/tmp/shot.xwd "/w/$d/gui-wine.png"; } || true
    echo "gui alive after 8s: $alive" >>"$log"
    kill "$gpid" 2>/dev/null || true
    wineserver -k 2>/dev/null || true
    sleep 1
  done
  cat "$log"
  cp "$log" /w/win32-xp/wine.log; cp "$log" /w/win64/wine.log
  tar cf - -C /w win32-xp win64 >&3
}

case "${1:-}" in
  --inside-build) inside_build; exit 0 ;;
  --inside-wine) inside_wine; exit 0 ;;
esac
# --wine-only: reuse existing build/win32-xp and build/win64 and rerun only the Wine stage.

root="$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)"
cd "$root"
mkdir -p build/win32-xp build/win64
tarf="build/.win-artifacts.tar"
if [ "${1:-}" != "--wine-only" ]; then
# Explicit list: bsdtar --exclude is unanchored, so "--exclude ./build" would also drop scripts/build.
COPYFILE_DISABLE=1 tar cf - Makefile app core platform scripts data tests |
  docker run --rm -i "$BUILD_IMAGE" sh -c \
    'mkdir -p /w /deps && tar xf - -C /w && sh /w/scripts/build/win_gui_docker.sh --inside-build' >"$tarf"
tar xf "$tarf" -C build
rm -f "$tarf"
fi

if [ "${1:-}" != "--no-wine" ]; then
  # Wine needs x86 Linux; on an arm64 host this runs under Docker's amd64 emulation and may be slow.
  w="$root/build/.wine-in"; rm -rf "$w"; mkdir -p "$w/scripts/build"
  cp -R build/win32-xp build/win64 "$w/"
  cp scripts/build/win_gui_docker.sh "$w/scripts/build/"
  mkdir -p "$w/fixtures"
  cp tests/fixtures/adv360/layout1.txt tests/fixtures/adv360/led1.txt tests/fixtures/adv360/settings.txt "$w/fixtures/"
  if COPYFILE_DISABLE=1 tar cf - -C "$w" . |
    docker run --rm -i --platform linux/amd64 "$WINE_IMAGE" sh -c \
      'mkdir -p /w && tar xf - -C /w && sh /w/scripts/build/win_gui_docker.sh --inside-wine' >"$tarf"; then
    tar xf "$tarf" -C build
  else
    echo "wine smoke stage failed (build artifacts are still valid)" >&2
  fi
  rm -rf "$w" "$tarf"
fi
ls -l build/win32-xp build/win64
