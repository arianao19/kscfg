#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Cross-build the Windows XP i686 artifacts with MinGW-w64. Requires:
#   - i686-w64-mingw32-g++-posix (posix thread model; see CXX below)
#   - FLTK 1.3.11 source tree at $FLTK_SRC and its Windows build at $FLTK_BUILD
#     (CMake cross build: -DCMAKE_SYSTEM_NAME=Windows -DCMAKE_C_COMPILER=i686-w64-mingw32-gcc-posix
#      -DCMAKE_CXX_COMPILER=i686-w64-mingw32-g++-posix -DOPTION_BUILD_SHARED_LIBS=OFF
#      -DFLTK_BUILD_TEST=OFF -DFLTK_BUILD_FLUID=OFF -DOPTION_BUILD_FLUID=OFF -DFLTK_BUILD_GL=OFF)
# Outputs: build/win32-xp/kscfg-cli.exe, kscfg-tui.exe, kscfg-gui.exe
set -eu
root="$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)"
cd "$root"
: "${FLTK_SRC:?set FLTK_SRC to the FLTK 1.3.11 source directory}"
: "${FLTK_BUILD:?set FLTK_BUILD to the cross-built FLTK 1.3.11 build directory}"
# -posix: with GCC >= 13 the win32-thread libstdc++ imports Vista-only condition-variable APIs
# (InitializeConditionVariable...), so the .exe would not start on XP. Build FLTK with -posix too.
CXX="${MINGW_CXX:-i686-w64-mingw32-g++-posix}"
OUT="$root/build/win32-xp"
mkdir -p "$OUT"
CORE="core/line_document.cpp core/adv360_catalog.cpp core/adv360_layout.cpp core/adv360_led.cpp core/adv360_settings.cpp core/adv360_validate.cpp core/descriptor.cpp core/device_registry.cpp core/legacy_format.cpp core/family_catalog.cpp core/smartset.cpp core/legacy_workspace.cpp core/presets.cpp core/protobuf_wire.cpp core/zmk_studio.cpp core/zmk_edit.cpp core/workspace.cpp core/diff.cpp core/session.cpp core/transaction.cpp platform/win32/win32_fs.cpp platform/win32/win32_env.cpp platform/win32/win32_serial.cpp platform/win32/win32_ble.cpp"
FLAGS="-std=c++98 -O2 -Wall -Wextra -Werror -Wshadow -Wconversion -fno-exceptions -fno-rtti -D_WIN32_WINNT=0x0501 -DWINVER=0x0501 -I. -Icore"
# CLI and TUI use only the static C/C++ runtime.
$CXX $FLAGS $CORE app/cli_main.cpp -o "$OUT/kscfg-cli.exe" -static -static-libgcc -static-libstdc++ -lsetupapi
$CXX $FLAGS $CORE app/tui_screen.cpp app/tui_model.cpp app/tui_zmk.cpp app/tui_main.cpp app/tui_term_win.cpp -o "$OUT/kscfg-tui.exe" -static -static-libgcc -static-libstdc++ -lsetupapi
# GUI links the static FLTK 1.3.11 Win32 library.
$CXX $FLAGS -isystem "$FLTK_SRC" -isystem "$FLTK_BUILD" $CORE app/gui_main.cpp \
  -o "$OUT/kscfg-gui.exe" "$FLTK_BUILD/lib/libfltk_images.a" "$FLTK_BUILD/lib/libfltk_png.a" \
  "$FLTK_BUILD/lib/libfltk_jpeg.a" "$FLTK_BUILD/lib/libfltk_z.a" "$FLTK_BUILD/lib/libfltk.a" \
  -lole32 -luuid -lcomctl32 -lws2_32 -lgdi32 -lwinspool -lsetupapi -mwindows \
  -static -static-libgcc -static-libstdc++
# Keyboard artwork next to the exe (kscfg-gui looks in <exe dir>/data/ui).
for f in data/ui/*/*.png data/ui/*/*.jpg; do
  mkdir -p "$OUT/$(dirname "$f")"
  cp "$f" "$OUT/$f"
done
echo "built: $OUT/kscfg-cli.exe $OUT/kscfg-tui.exe $OUT/kscfg-gui.exe"
