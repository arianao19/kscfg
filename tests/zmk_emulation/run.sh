#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Edits the keymap of real ZMK firmware over Bluetooth LE without any hardware: ZMK runs as a Linux
# program (Zephyr native_sim) on one virtual controller, BlueZ and kscfg-cli use the other.
#
# Run it in a throwaway Ubuntu 24.04 VM, not on a desktop: it restarts Bluetooth, deletes the
# pairings of the virtual adapter and needs sudo. Downloads about 3 GB into WORK.
#   sudo apt-get install linux-modules-extra-$(uname -r) bluez libbluetooth-dev libdbus-1-dev \
#     libglib2.0-dev libudev-dev libreadline-dev libical-dev pkg-config g++ make python3-venv \
#     python3-dbus python3-gi git cmake ninja-build device-tree-compiler gperf python3-dev xz-utils
# usage: tests/zmk_emulation/run.sh [WORK]
set -eu
here="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
root="$(CDPATH= cd -- "$here/../.." && pwd)"
work="${1:-$HOME/kscfg-zmk}"
bluez=5.72
bluez_sha256=499d7fa345a996c1bb650f5c6749e1d929111fa6ece0be0e98687fee6124536e
zmk_commit=603bc3c75759ae59ead26d7e772f91157833a2e8
address=00:AA:01:01:00:01
[ -z "$(ls /sys/class/bluetooth 2>/dev/null)" ] || [ "${KSCFG_ZMK_FORCE:-}" = 1 ] || {
  echo "this machine already has a Bluetooth adapter; use a VM without one" >&2; exit 1; }
mkdir -p "$work"
cd "$work"

if [ ! -x "bluez-$bluez/emulator/btvirt" ]; then
  curl -fsSLO "https://www.kernel.org/pub/linux/bluetooth/bluez-$bluez.tar.xz"
  echo "$bluez_sha256  bluez-$bluez.tar.xz" | sha256sum -c - >/dev/null
  tar xf "bluez-$bluez.tar.xz"
  cd "bluez-$bluez"
  # The emulated 5.2 controller cannot connect to a plain (legacy) advertiser, which ZMK is.
  sed -i 's/type = BTDEV_TYPE_BREDRLE52;/type = BTDEV_TYPE_BREDRLE;/' emulator/main.c
  ./configure --enable-testing --disable-systemd --disable-cups --disable-obex --disable-manpages \
    --disable-client --disable-monitor >/dev/null
  make -j"$(nproc)" emulator/btvirt >/dev/null 2>&1
  cd ..
fi

[ -d venv ] || python3 -m venv venv
. venv/bin/activate
if [ ! -d zmk/.west ]; then
  git init -q zmk
  git -C zmk fetch -q --depth 1 https://github.com/zmkfirmware/zmk "$zmk_commit"
  git -C zmk checkout -q FETCH_HEAD
  pip -q install west
  (cd zmk && west init -l app >/dev/null && west update --narrow -o=--depth=1 >/dev/null 2>&1)
  pip -q install -r zmk/zephyr/scripts/requirements-base.txt protobuf grpcio-tools
  # Simulated time stands still in a busy loop, so waiting for buffer space has to sleep.
  sed -i 's/^        if (claim_len == 0) {$/&\n            k_sleep(K_MSEC(1));/' zmk/app/src/studio/rpc.c
  grep -q 'k_sleep(K_MSEC(1));' zmk/app/src/studio/rpc.c
fi
(cd zmk/app && west zephyr-export >/dev/null 2>&1 &&
  ZEPHYR_TOOLCHAIN_VARIANT=host west build -d "$work/build" -b native_sim//zmk_test_mock -p -- \
    -DZMK_CONFIG="$here" >"$work/build.log" 2>&1) || { tail -20 "$work/build.log" >&2; exit 1; }
make -C "$root" cli tui >/dev/null
cli="$root/build/kscfg-cli"

cat >"$work/keyboard.sh" <<END
#!/bin/sh
# Switches the emulated keyboard off and on. Its flash stays in $work/flash.bin.
pkill -x zmk.exe && sleep 1
hciconfig hci1 down
nohup stdbuf -oL "$work/build/zephyr/zmk.exe" --bt-dev=hci1 --flash="$work/flash.bin" >"$work/zmk.log" 2>&1 &
END
cleanup() { sudo pkill -x zmk.exe; sudo pkill -x btvirt; }
trap cleanup EXIT INT TERM
sudo modprobe hci_vhci
sudo pkill -x btvirt || true
sudo systemctl stop bluetooth
sudo sh -c 'rm -rf /var/lib/bluetooth/00:AA:01:00:00:00'
sudo rm -f flash.bin
sudo sh -c "nohup '$work/bluez-$bluez/emulator/btvirt' -l2 >/dev/null 2>&1 &"
sleep 2
sudo systemctl start bluetooth
sleep 2
sudo hciconfig hci0 up
sudo /usr/bin/python3 "$here/pair.py" sh "$work/keyboard.sh"
sleep 3

fail() { echo "FAIL: $1" >&2; exit 1; }
zmk() { command=$1; shift; "$cli" "$command" --device "ble:$address" "$@" 2>&1; }
unlocked() { for _ in $(seq 40); do zmk zmk-info | grep -q '^layer 2 Num bindings=16$' && return; sleep 1; done; fail "never unlocked"; }

"$cli" zmk-ports | grep -q "^ble:$address" || fail "keyboard not listed"
zmk zmk-info | grep -q 'keyboard is locked' || fail "locked keyboard not reported"
unlocked
zmk zmk-set --layer Base --position 0 --action lshf+a --dry-run | grep -q '^- Key Press q$' || fail "plan"
zmk zmk-keymap --layer Base | grep -q '^  0.Key Press q$' || fail "dry run changed the key"
zmk zmk-set --layer Base --position 0 --action lshf+a --yes | grep -q '^saved in the keyboard' || fail "key press"
zmk zmk-set --layer Fn --position 5 --behavior layer-tap --param1 Num --param2 spc --yes | grep -q '^saved' || fail "layer-tap"
zmk zmk-set --layer Fn --position 6 --behavior bluetooth --param1 "select profile" --param2 2 --yes | grep -q '^saved' || fail "bluetooth"
zmk zmk-set --layer Fn --position 1 --behavior bluetooth --param1 nonsense --yes | grep -q 'do not fit' || fail "bad value accepted"
python3 -I "$root/tests/tui_smoke.py" --zmk "ble:$address" || fail "TUI"
echo "edited over Bluetooth with the CLI and the TUI"

sudo pkill -9 -x zmk.exe
bluetoothctl disconnect "$address" >/dev/null || true
for _ in $(seq 20); do off=$(zmk zmk-info || true); case $off in *'not connected'*) break;; esac; sleep 1; done
case $off in *'not connected'*) ;; *) fail "keyboard that is off: $off";; esac
sudo sh "$work/keyboard.sh"
sleep 1
bluetoothctl connect "$address" >/dev/null || fail "reconnect"
unlocked
zmk zmk-keymap --layer Base | grep -q '^  2.Key Press b$' || fail "TUI edit lost after a restart"
zmk zmk-keymap | grep -q '^  5.Layer-Tap Num spc$' || fail "layer-tap lost after a restart"
zmk zmk-keymap | grep -q '^  6.Bluetooth Select Profile 2$' || fail "bluetooth lost after a restart"
# What the restarted firmware types for key 0: Left Shift (0x02) with keyboard usage 0x04.
sudo grep -a -q 'position 0 keycode 0x2070004' zmk.log || fail "key 0 does not type Shift+A"
echo "zmk emulation passed: the edits survive a restart and key 0 types Shift+A"
