#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# A mistyped or incomplete command must never write to the keyboard files.
set -eu
cli="$(pwd)/build/kscfg-cli"
tmp="$(mktemp -d "${TMPDIR:-/tmp}/kscfg-safety-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT INT TERM
dev="$tmp/dev"; app="$tmp/app"
mkdir -p "$dev/layouts" "$dev/lighting" "$dev/settings" "$tmp/se2/active"
printf '<base>\r\n[a]>[b]\r\n{q}>{h}{i}\r\n' > "$dev/layouts/layout1.txt"
printf '[IND1]>[caps][1][2][3]\r\n' > "$dev/lighting/led1.txt"
printf 'model=Advantage 360\r\nprofile=1\r\n' > "$dev/settings/settings.txt"
printf '{mpedal}>{h}{i}\r\n' > "$tmp/se2/active/pedals.txt"
sum() { (cd "$tmp" && find dev se2 -type f -exec cksum {} \; | sort); }
before="$(sum)"
refuse() {
  if "$cli" "$@" --source "$dev" --app-data "$app" </dev/null >"$tmp/out" 2>&1; then
    echo "accepted: $*" >&2; cat "$tmp/out" >&2; exit 1
  fi
  [ "$(sum)" = "$before" ] || { echo "changed files: $*" >&2; exit 1; }
}
remap="--profile 1 --layer base --position a --action c"
refuse set-remap $remap --yes -dry-run
refuse set-remap $remap --yes --dryrun=1
refuse set-remap $remap --yes --readonly=1
refuse set-remap $remap --yes --read-only
refuse set-remap $remap
refuse set-macro --profile 1 --layer base --trigger q --yes --tokens a, b
refuse unlock --yes --dry-run
refuse export --profile 1 --dest "$dev/snap"
refuse validate --profile 7
refuse export --profile 1 --dest "$tmp/missing/../dev/snap"
(cd "$dev" && if "$cli" export --source . --app-data "$app" --profile 1 --dest snap >/dev/null 2>&1; then
  echo "exported into the device through a relative path" >&2; exit 1; fi)
[ "$(sum)" = "$before" ] || { echo "export changed the device" >&2; exit 1; }
se2="--model savant-elite2 --source $tmp/se2 --app-data $app"
if "$cli" set-pedal $se2 --pedal mpedal --yes >/dev/null 2>&1; then
  echo "set-pedal without --tokens cleared the pedal" >&2; exit 1; fi
[ "$(sum)" = "$before" ] || { echo "pedal changed" >&2; exit 1; }
# Restore round trip for another model.
"$cli" set-pedal $se2 --pedal mpedal --tokens a --yes >/dev/null
name="$("$cli" backups $se2)"
"$cli" restore $se2 --backup "$name" --yes >/dev/null
[ "$(sum)" = "$before" ] || { echo "restore did not bring the pedal back" >&2; exit 1; }
"$cli" disable $se2 --pedal mpedal --yes >/dev/null
grep -q '^\[mpedal\]>' "$tmp/se2/active/pedals.txt"
# ZMK edits: refused before any device is opened.
expect2() { rc=0; "$cli" "$@" >/dev/null 2>&1 || rc=$?; [ "$rc" = 2 ] || { echo "accepted: $*" >&2; exit 1; }; }
expect2 zmk-set --read-only --device "$tmp/none" --layer 0 --position 0 --action a --yes
expect2 zmk-set --device "$tmp/none" --layer 0 --position 0 --action a --behavior 1 --yes
expect2 zmk-set --device "$tmp/none" --layer 0 --position x --action a --yes
expect2 zmk-keymap --dry-run --device "$tmp/none"
echo "CLI safety smoke OK"
