# Hardware test checklist (Advantage 360 SmartSet, wired)

Run on a real keyboard only after `make check`, `make check-cli` and the build for your OS pass.
Never run as root. Use a fresh app-data directory or the default one; backups are mandatory.

## Preparation

1. Connect the keyboard; open the v-Drive with the documented SmartSet + v-Drive hotkey.
2. Find the mounted path (macOS typically `/Volumes/ADV360`, Linux/BSD by mount point).
3. Record app version, OS version, keyboard firmware (`settings/settings.txt` `kbd_fw_r`),
   and the active profile.
4. Take a read-only snapshot of the v-Drive (layouts/, lighting/, settings/) for the fixture
   corpus (review personal macro text before sharing).

## CLI sequence (example with `--source /Volumes/ADV360`)

```sh
CLI=./build/kscfg-cli
SRC=/Volumes/ADV360
APP="$HOME/Library/Application Support/kscfg"

$CLI inspect --source "$SRC" --app-data "$APP"
$CLI validate --source "$SRC" --app-data "$APP"
$CLI view --source "$SRC" --app-data "$APP" --profile 1 --layer base

# 1. Dry-run one remap on a non-critical key; verify only the expected line diffs.
$CLI set-remap --source "$SRC" --app-data "$APP" --profile 1 \
  --layer base --position a --action b --dry-run

# 2. Apply; confirm backup path and reload instruction.
$CLI set-remap --source "$SRC" --app-data "$APP" --profile 1 \
  --layer base --position a --action b --yes
```

5. Eject/unmount as instructed, reload on the keyboard (documented hotkey), re-open the v-Drive.
6. Re-run `inspect --profile 1` and confirm the new binding is present and read-back verified.
7. Test persistence: key press behaves as remapped on the keyboard; profile 0 is untouched.
8. Test macro, tap-and-hold, and LED edits similarly (dry-run first, one at a time), then verify.
9. Restore the backup copied under `<app-data>/backups/<timestamp>/layouts|lighting|settings`
   using the same diff/confirm/write flow; verify restored content byte-for-byte.
10. Repeat `inspect` on all profiles and confirm unknown lines/comments were preserved.

## TUI and GUI smoke

- TUI: `./build/kscfg-tui --source "$SRC"` (or without `--source` when volume is mounted):
  navigate profiles/layers, assign an action with the search picker, `w` review/confirm, `q` quit.
- GUI: `./build/kscfg-gui --source "$SRC"`: Open, select key, assign valid token, Validate,
  Write (review/confirm). Confirm backup path in the status line.

## Pass criteria

- [ ] No partial writes; target is either old or new complete content after any failure.
- [ ] Backup exists before every write and restores cleanly.
- [ ] Unknown lines, comments, CRLF/LF and untouched lines survive byte-for-byte.
- [ ] Profile 0 is never written; firmware fields in `settings.txt` unchanged.
- [ ] Validation errors block writes; warnings require explicit confirmation.
- [ ] Eject/reload instructions are correct for the connected model.
- [ ] Snapshot saved under `tests/fixtures/real/` (redacted) and referenced in the release notes.
