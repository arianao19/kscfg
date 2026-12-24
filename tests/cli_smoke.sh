#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later

# Headless CLI smoke test using POSIX filesystem operations on a throwaway fixture tree.
set -eu

root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
cli="$root/build/kscfg-cli"
[ -x "$cli" ] || { echo "missing $cli; run make cli" >&2; exit 1; }

tmp="$(mktemp -d "${TMPDIR:-/tmp}/kscfg-cli-smoke-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT INT TERM
mkdir -p "$tmp/dev/layouts" "$tmp/dev/lighting" "$tmp/dev/settings" "$tmp/app"
cp "$root/tests/fixtures/adv360/layout1.txt" "$tmp/dev/layouts/layout1.txt"
cp "$root/tests/fixtures/adv360/led1.txt" "$tmp/dev/lighting/led1.txt"
cp "$root/tests/fixtures/adv360/settings.txt" "$tmp/dev/settings/settings.txt"

out="$("$cli" inspect --source "$tmp/dev" --app-data "$tmp/app" --profile 1)"
printf '%s\n' "$out" | grep -q "firmware: 1.0.69"
printf '%s\n' "$out" | grep -q "profile 1:"

"$cli" validate --source "$tmp/dev" --app-data "$tmp/app" >/dev/null

out="$("$cli" view --source "$tmp/dev" --app-data "$tmp/app" --profile 1 --layer base --position caps)"
printf '%s\n' "$out" | grep -q "custom \[caps\]>\[lctr\]"

out="$("$cli" set-remap --source "$tmp/dev" --app-data "$tmp/app" --profile 1 \
  --layer base --position a --action b --dry-run)"
printf '%s\n' "$out" | grep -q "changed"
if grep -q '\[a\]>\[b\]' "$tmp/dev/layouts/layout1.txt"; then
  echo "dry-run modified the device file" >&2; exit 1
fi

if "$cli" set-remap --source "$tmp/dev" --app-data "$tmp/app" --profile 1 \
  --layer base --position a --action b < /dev/null >/dev/null 2>&1; then
  echo "edit without --yes succeeded without confirmation" >&2; exit 1
fi

"$cli" set-remap --source "$tmp/dev" --app-data "$tmp/app" --profile 1 \
  --layer base --position a --action b --yes >/dev/null
grep -q '^\[a\]>\[b\]' "$tmp/dev/layouts/layout1.txt"
find "$tmp/app/backups" -name layout1.txt -print | grep -q layout1.txt
test ! -f "$tmp/app/write.lock"

"$cli" set-led --source "$tmp/dev" --app-data "$tmp/app" --profile 1 \
  --indicator 1 --func caps --rgb 9,8,7 --yes >/dev/null
grep -q '^\[IND1\]>\[caps\]\[9\]\[8\]\[7\]' "$tmp/dev/lighting/led1.txt"

"$cli" set-macro --source "$tmp/dev" --app-data "$tmp/app" --profile 1 \
  --layer base --trigger hk4 --tokens "x,y" --yes >/dev/null
grep -q '^{hk4}>{x}{y}' "$tmp/dev/layouts/layout1.txt"

"$cli" set-taphold --source "$tmp/dev" --app-data "$tmp/app" --profile 1 \
  --layer base --position q --tap q --ms 250 --hold lctr --yes >/dev/null
grep -q '^\[q\]>\[q\]\[t&h250\]\[lctr\]' "$tmp/dev/layouts/layout1.txt"

"$cli" disable --source "$tmp/dev" --app-data "$tmp/app" --profile 1 \
  --layer base --position q --yes >/dev/null
grep -q '^\[q\]>\[null\]' "$tmp/dev/layouts/layout1.txt"

"$cli" reset --source "$tmp/dev" --app-data "$tmp/app" --profile 1 \
  --layer base --position q --yes >/dev/null
grep -q '^\*\[q\]>\[null\]' "$tmp/dev/layouts/layout1.txt"
"$cli" view --source "$tmp/dev" --profile 1 --layer base --position q | grep -q 'default q$'

# settings.txt is read-only like the official 360 app: refused, file unchanged.
before_settings="$(cksum < "$tmp/dev/settings/settings.txt")"
if "$cli" set-setting --source "$tmp/dev" --app-data "$tmp/app" \
  --key profile --value 3 --yes >/dev/null 2>&1; then
  echo "set-setting unexpectedly succeeded" >&2; exit 1
fi
[ "$before_settings" = "$(cksum < "$tmp/dev/settings/settings.txt")" ]

# Other SmartSet models (--model): edit only the layout/pedal file, settings untouched.
cp -R "$root/tests/fixtures/tko" "$tmp/tko"
tko_settings="$(cksum < "$tmp/tko/settings/kbd_settings.txt")"
"$cli" validate --model tko --source "$tmp/tko" --app-data "$tmp/app" | grep -q "errors=0"
if "$cli" set-remap --model tko --source "$tmp/tko" --app-data "$tmp/app" --layer top \
  --position caps --action nope --yes >/dev/null 2>&1; then
  echo "unknown TKO action unexpectedly accepted" >&2; exit 1
fi
"$cli" set-remap --model tko --source "$tmp/tko" --app-data "$tmp/app" --layer fn \
  --position mute --action vol- --yes >/dev/null
grep -q "fn \[mute\]>\[vol-\]" "$tmp/tko/layouts/layout1.txt"
[ "$tko_settings" = "$(cksum < "$tmp/tko/settings/kbd_settings.txt")" ]
# disable and reset mean the same on every model.
"$cli" disable --model tko --source "$tmp/tko" --app-data "$tmp/app" --position caps --yes >/dev/null
grep -q "^\[caps\]>\[null\]" "$tmp/tko/layouts/layout1.txt"
"$cli" reset --model tko --source "$tmp/tko" --app-data "$tmp/app" --position caps --yes >/dev/null
if grep -q "\[caps\]>" "$tmp/tko/layouts/layout1.txt"; then echo "reset kept the TKO line" >&2; exit 1; fi
cp -R "$root/tests/fixtures/advantage2" "$tmp/adv2"
"$cli" set-remap --model advantage2 --source "$tmp/adv2" --app-data "$tmp/app" --layer keypad \
  --position menu --action mute --yes >/dev/null
grep -q "^\[menu\]>\[mute\]" "$tmp/adv2/active/qwerty.txt"
cp -R "$root/tests/fixtures/savant-elite2" "$tmp/se2"
"$cli" set-pedal --model savant-elite2 --source "$tmp/se2" --app-data "$tmp/app" \
  --pedal rpedal --tokens -lctrl,v,+lctrl --yes >/dev/null
grep -q "{rpedal}>{-lctrl}{v}{+lctrl}" "$tmp/se2/active/pedals.txt"
if "$cli" --read-only set-pedal --model savant-elite2 --source "$tmp/se2" --pedal lpedal \
  --tokens b --yes >/dev/null 2>&1; then
  echo "--read-only did not block set-pedal" >&2; exit 1
fi

echo "cli smoke OK"
