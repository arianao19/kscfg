#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Cross-build the x86_64 macOS 10.6.8 slice on a modern Mac using a user-supplied 10.6 SDK.
# Env: MACOSX10_6_SDK (required), FLTK131_SRC (default /tmp/deps/fltk-release-1.3.11),
#      FLTK131_BUILD (default /tmp/fltk106), OUT_DIR (default /tmp/slbuild)
set -eu
root="$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)"
SDK="${MACOSX10_6_SDK:?set MACOSX10_6_SDK to a MacOSX10.6.sdk directory}"
FLTK_SRC="${FLTK131_SRC:-/tmp/deps/fltk-release-1.3.11}"
FLTK_BUILD="${FLTK131_BUILD:-/tmp/fltk106}"
OUT="${OUT_DIR:-/tmp/slbuild}"
mkdir -p "$OUT"
# The SDK must contain crt1.10.6.o (modern SDKs carry it; older SDKs may need it copied).
if [ ! -f "$SDK/usr/lib/crt1.10.6.o" ]; then
  MODERN_SDK="$(xcrun --show-sdk-path 2>/dev/null || true)"
  if [ -n "$MODERN_SDK" ] && [ -f "$MODERN_SDK/usr/lib/crt1.10.6.o" ]; then
    cp "$MODERN_SDK/usr/lib/crt1.10.6.o" "$SDK/usr/lib/"
  else
    echo "missing crt1.10.6.o in $SDK" >&2; exit 1
  fi
fi
if [ ! -f "$FLTK_BUILD/lib/libfltk.a" ]; then
  cmake -S "$FLTK_SRC" -B "$FLTK_BUILD" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_SYSTEM_NAME=Darwin \
    -DCMAKE_OSX_ARCHITECTURES=x86_64 -DCMAKE_OSX_DEPLOYMENT_TARGET=10.6 \
    -DCMAKE_OSX_SYSROOT="$SDK" -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
    -DCMAKE_C_FLAGS="-target x86_64-apple-darwin10 -mmacosx-version-min=10.6 -isysroot $SDK" \
    -DCMAKE_CXX_FLAGS="-target x86_64-apple-darwin10 -mmacosx-version-min=10.6 -isysroot $SDK -stdlib=libstdc++ -Wno-deprecated -Wno-deprecated-declarations -Wno-shift-sign-overflow -Wno-error -include $root/compat/darwin10_sec.h" \
    -DCMAKE_EXE_LINKER_FLAGS="-target x86_64-apple-darwin10 -mmacosx-version-min=10.6 -isysroot $SDK -stdlib=libstdc++" \
    -DOPTION_BUILD_SHARED_LIBS=OFF -DFLTK_BUILD_TEST=OFF -DFLTK_BUILD_FLUID=OFF \
    -DOPTION_BUILD_FLUID=OFF -DFLTK_BUILD_GL=OFF -DOPTION_BUILD_GL=OFF \
    -DOPTION_BUILD_FORMS=OFF -DFLTK_BUILD_FORMS=OFF \
    -DOPTION_USE_SYSTEM_LIBPNG=OFF -DOPTION_USE_SYSTEM_ZLIB=OFF
  cmake --build "$FLTK_BUILD" -j8
fi
cd "$root"
FLAGS=(-std=c++03 -O2 -g -target x86_64-apple-darwin10 -mmacosx-version-min=10.6 -isysroot "$SDK" -stdlib=libstdc++ -Wall -Wextra -Wpedantic -Werror -Wshadow -Wconversion -fno-exceptions -fno-rtti -Wno-deprecated -I. -Icore -Itests)
CORE=(core/line_document.cpp core/adv360_catalog.cpp core/adv360_layout.cpp core/adv360_led.cpp core/adv360_settings.cpp core/adv360_validate.cpp core/descriptor.cpp core/device_registry.cpp core/legacy_format.cpp core/family_catalog.cpp core/smartset.cpp core/legacy_workspace.cpp core/presets.cpp core/protobuf_wire.cpp core/zmk_studio.cpp core/zmk_edit.cpp core/workspace.cpp core/diff.cpp core/session.cpp core/transaction.cpp platform/posix/posix_fs.cpp platform/posix/posix_env.cpp platform/posix/posix_serial.cpp)
clang++ "${FLAGS[@]}" "${CORE[@]}" app/cli_main.cpp -o "$OUT/kscfg-cli"
clang++ "${FLAGS[@]}" "${CORE[@]}" app/tui_screen.cpp app/tui_model.cpp app/tui_zmk.cpp app/tui_main.cpp app/tui_term_posix.cpp -o "$OUT/kscfg-tui"
clang++ "${FLAGS[@]}" "${CORE[@]}" -isystem "$FLTK_SRC" -isystem "$FLTK_BUILD" app/gui_main.cpp \
  -o "$OUT/kscfg-gui" "$FLTK_BUILD/lib/libfltk_images.a" "$FLTK_BUILD/lib/libfltk_png.a" \
  "$FLTK_BUILD/lib/libfltk_jpeg.a" "$FLTK_BUILD/lib/libfltk_z.a" "$FLTK_BUILD/lib/libfltk.a" -lpthread -framework Cocoa -framework Carbon -framework ApplicationServices
echo "built 10.6 x86_64 slice: $OUT/kscfg-cli $OUT/kscfg-tui $OUT/kscfg-gui"
