#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Full Advantage 360 SmartSet emulation smoke test: an emulated 9-profile v-Drive folder is
# created under a throwaway temp dir; no physical keyboard or mounted volume is touched.
set -eu
root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
cli="$root/build/kscfg-cli"
[ -x "$cli" ] || { echo "missing $cli; run make cli" >&2; exit 1; }
tmp="$(mktemp -d "${TMPDIR:-/tmp}/kinesis-emu-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT INT TERM
dev="$tmp/ADV360"
app="$tmp/app"
mkdir -p "$dev/layouts" "$dev/lighting" "$dev/settings"
for i in 1 2 3 4 5 6 7 8 9; do
  cp "$root/tests/fixtures/adv360/layout1.txt" "$dev/layouts/layout$i.txt"
  cp "$root/tests/fixtures/adv360/led1.txt" "$dev/lighting/led$i.txt"
done
cp "$root/tests/fixtures/adv360/settings.txt" "$dev/settings/settings.txt"
echo "[1] inspect/validate/view all emulated profiles"
"$cli" --read-only inspect --source "$dev" --app-data "$app" --profile 1 >/dev/null
"$cli" --read-only validate --source "$dev" --app-data "$app" >/dev/null
"$cli" --read-only view --source "$dev" --app-data "$app" --profile 1 --layer base >/dev/null

echo "[2] full draft/edit/write cycle on emulated v-Drive"
"$cli" set-remap --source "$dev" --app-data "$app" --profile 1 --layer base \
  --position a --action b --yes >/dev/null
"$cli" set-taphold --source "$dev" --app-data "$app" --profile 1 --layer base \
  --position q --tap q --ms 250 --hold lctr --yes >/dev/null
"$cli" set-macro --source "$dev" --app-data "$app" --profile 1 --layer base \
  --trigger hk4 --tokens "x,y,s5" --yes >/dev/null
"$cli" disable --source "$dev" --app-data "$app" --profile 1 --layer base \
  --position q --yes >/dev/null
"$cli" set-led --source "$dev" --app-data "$app" --profile 1 --indicator 1 \
  --func caps --rgb 9,8,7 --yes >/dev/null
if "$cli" set-setting --source "$dev" --app-data "$app" --key profile --value 3 --yes >/dev/null 2>&1; then
  echo "set-setting must be refused (settings.txt read-only)" >&2; exit 1
fi
"$cli" preset --source "$dev" --app-data "$app" --profile 2 --id dvorak --yes >/dev/null
grep -q '^\[a\]>\[b\]' "$dev/layouts/layout1.txt"
grep -q '^\*\[q\]>\[q\]\[t&h250\]\[lctr\]' "$dev/layouts/layout1.txt"
grep -q '^{hk4}>{x}{y}{s5}' "$dev/layouts/layout1.txt"
grep -q '^\[IND1\]>\[caps\]\[9\]\[8\]\[7\]' "$dev/lighting/led1.txt"
cmp -s "$root/tests/fixtures/adv360/settings.txt" "$dev/settings/settings.txt"
grep -q 'kbd_fw_r=1.0.69' "$dev/settings/settings.txt"
grep -q '^\[q\]>\[apos\]' "$dev/layouts/layout2.txt"

echo "[3] backups/restore/export/import on emulated v-Drive"
backups="$("$cli" backups --source "$dev" --app-data "$app")"
[ -n "$backups" ] || { echo "no backups created" >&2; exit 1; }
latest="$(printf '%s\n' "$backups" | head -1)"
"$cli" restore --source "$dev" --app-data "$app" --profile 1 --backup "$latest" --dry-run >/dev/null
"$cli" restore --source "$dev" --app-data "$app" --profile 1 --backup "$latest" --yes >/dev/null
"$cli" export --source "$dev" --app-data "$app" --profile 1 --dest "$tmp/export" >/dev/null
test -f "$tmp/export/manifest.txt"
test -f "$tmp/export/layouts/layout1.txt"
"$cli" set-remap --source "$dev" --app-data "$app" --profile 1 --layer base \
  --position a --action c --yes >/dev/null
"$cli" import --source "$dev" --app-data "$app" --profile 1 --from "$tmp/export" --dry-run >/dev/null
"$cli" import --source "$dev" --app-data "$app" --profile 1 --from "$tmp/export" --yes >/dev/null

echo "[4] validation after emulated changes"
"$cli" --read-only validate --source "$dev" --app-data "$app" >/dev/null
# read-only safety: a write-protected emulated tree must remain byte-identical
before="$(find "$tmp/export" -type f -exec cksum {} \; | sort)"
chmod -R a-w "$tmp/export"
"$cli" --read-only inspect --source "$dev" --app-data "$app" --profile 1 >/dev/null
"$cli" --read-only validate --source "$dev" --app-data "$app" >/dev/null
after="$(find "$tmp/export" -type f -exec cksum {} \; | sort)"
[ "$before" = "$after" ]
chmod -R u+w "$tmp/export"

if [ -x "$root/build/kscfg-gui" ]; then
  KINESIS_GUI_AUTOCLOSE_MS=150 "$root/build/kscfg-gui" --source "$dev" --app-data "$app" >/dev/null
fi
echo "emulation smoke OK (9 profiles, edit/write/backup/restore/export/import, read-only guard)"
