#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Package the host arm64 FLTK GUI into an ad-hoc signed .app bundle under dist/.
set -eu
root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
cd "$root"
[ -x build/kscfg-gui ] || { echo "build/kscfg-gui missing; run make gui" >&2; exit 1; }
app="$root/dist/Kscfg.app"
rm -rf "$app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
if [ -n "${X86_64_GUI_BIN:-}" ] && [ -f "${X86_64_GUI_BIN}" ]; then
  lipo -create build/kscfg-gui "$X86_64_GUI_BIN" -output "$app/Contents/MacOS/Kscfg"
else
  cp build/kscfg-gui "$app/Contents/MacOS/Kscfg"
fi
cp LICENSE "$app/Contents/Resources/LICENSE"
cp THIRD_PARTY.md "$app/Contents/Resources/THIRD_PARTY.md"
cp README.md "$app/Contents/Resources/README.md"
cp docs/USER-GUIDE.md "$app/Contents/Resources/USER-GUIDE.md"
cp docs/SAFETY-CASE.md "$app/Contents/Resources/SAFETY-CASE.md"
cp docs/ACCESSIBILITY.md "$app/Contents/Resources/ACCESSIBILITY.md"
# Official SmartSet keyboard artwork (GPL-3.0, see THIRD_PARTY.md); found via ../Resources/data/ui.
for f in data/ui/*/*.png data/ui/*/*.jpg; do
  mkdir -p "$app/Contents/Resources/$(dirname "$f")"
  cp "$f" "$app/Contents/Resources/$f"
done
cat > "$app/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleName</key><string>Kscfg</string>
<key>CFBundleDisplayName</key><string>kscfg (unofficial)</string>
<key>CFBundleIdentifier</key><string>community.kscfg</string>
<key>CFBundleExecutable</key><string>Kscfg</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>0.2.0</string>
<key>CFBundleVersion</key><string>0.2.0</string>
<key>NSHighResolutionCapable</key><true/>
<key>NSBluetoothAlwaysUsageDescription</key><string>kscfg reads the key layout of a paired ZMK Studio keyboard over Bluetooth.</string>
<key>LSMinimumSystemVersion</key><string>10.6</string>
</dict></plist>
PLIST
printf 'APPL????' > "$app/Contents/PkgInfo"
codesign --force --deep --sign - "$app" >/dev/null 2>&1
codesign --verify --deep --strict "$app"
lipo -info "$app/Contents/MacOS/Kscfg"
vtool -show-build "$app/Contents/MacOS/Kscfg" | rtk grep -E "platform|minos|sdk" | head -4
echo "packaged $app"
