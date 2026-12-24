#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs the Windows Bluetooth backend against fake_bluetoothapis.cpp. Needs g++ and build/kscfg-cli.exe.
set -eu
cd "$(dirname "$0")/../.."
dir=build/ble
rm -rf "$dir"
mkdir -p "$dir"
cp build/kscfg-cli.exe "$dir/"
g++ -std=c++03 -O1 -Wall -Wextra -fno-exceptions -fno-rtti -I. -Icore -shared -static \
  -Wl,--kill-at tests/win32/fake_bluetoothapis.cpp core/*.cpp -o "$dir/BluetoothApis.dll"
: > "$dir/keyboard" # any file that opens stands for the service
cli() { "$dir/kscfg-cli.exe" "$@" | tr -d '\r'; }
fail() { echo "FAIL: $1" >&2; exit 1; }

cli zmk-info --device "ble:$dir/keyboard" | grep -q '^zmk_name: Fake ZMK$' || fail "device info"
cli zmk-keymap --device "ble:$dir/keyboard" | grep -c '^  [0-9]' | grep -qx 40 || fail "keymap in 27-byte pieces"
out=$(cli zmk-set --device "ble:$dir/keyboard" --layer Base --position 39 --action lshf+a --yes)
echo "$out" | grep -q '^+ Key Press lshf+a$' || fail "plan"
echo "$out" | grep -q '^saved in the keyboard and read back$' || fail "write"
if "$dir/kscfg-cli.exe" zmk-info --device "ble:$dir/absent" 2>/dev/null; then fail "absent keyboard opened"; fi
echo "windows Bluetooth smoke passed"
