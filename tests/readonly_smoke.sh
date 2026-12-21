#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Asserts read-only CLI operations and --dry-run never modify files or create app data.
set -eu
root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
cli="$root/build/kscfg-cli"
[ -x "$cli" ] || { echo "missing $cli; run make cli" >&2; exit 1; }
tmp="$(mktemp -d "${TMPDIR:-/tmp}/kinesis-readonly-XXXXXX")"
trap 'chmod -R u+w "$tmp" 2>/dev/null || true; rm -rf "$tmp"' EXIT INT TERM
mkdir -p "$tmp/dev/layouts" "$tmp/dev/lighting" "$tmp/dev/settings"
cp "$root/tests/fixtures/adv360/layout1.txt" "$tmp/dev/layouts/layout1.txt"
cp "$root/tests/fixtures/adv360/led1.txt" "$tmp/dev/lighting/led1.txt"
cp "$root/tests/fixtures/adv360/settings.txt" "$tmp/dev/settings/settings.txt"
before="$(find "$tmp/dev" -type f -exec cksum {} \; | sort)"
chmod -R a-w "$tmp/dev"
"$cli" --read-only inspect --source "$tmp/dev" --app-data "$tmp/app" --profile 1 >/dev/null
"$cli" --read-only validate --source "$tmp/dev" --app-data "$tmp/app" >/dev/null
"$cli" --read-only view --source "$tmp/dev" --app-data "$tmp/app" --profile 1 --layer base >/dev/null
"$cli" --read-only set-remap --source "$tmp/dev" --app-data "$tmp/app" --profile 1 \
  --layer base --position a --action b --yes >/dev/null 2>&1 && { echo "read-only edit allowed" >&2; exit 1; } || true
if "$cli" set-remap --source "$tmp/dev" --app-data "$tmp/app" --profile 1 \
  --layer base --position a --action b --dry-run >/dev/null; then :; else
  echo "dry-run failed on read-only fixture" >&2; exit 1
fi
after="$(find "$tmp/dev" -type f -exec cksum {} \; | sort)"
[ "$before" = "$after" ] || { echo "read-only operation modified device files" >&2; exit 1; }
[ ! -e "$tmp/app" ] || { echo "read-only operation created app-data dir" >&2; exit 1; }
chmod -R u+w "$tmp/dev"
echo "readonly smoke OK"
