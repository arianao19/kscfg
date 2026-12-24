# User guide

## Manual warnings

The official Advantage360 Direct Programming Guide says: "Do not edit the settings.txt file."
Like the official SmartSet app (its 360 settings save is disabled), this app never writes
`settings/settings.txt`; it only reads it (values are matched case-insensitively, e.g. the
firmware's `lock=off`). Change these on the keyboard: SmartSet + 1..9 loads a profile,
SmartSet + Right Ctrl + L toggles program lock. The guide also notes macOS may not
eject the v-Drive cleanly; treat an eject error there as informational (close/refresh v-Drive on
the keyboard instead).

## Safety model

- Untouched file lines are preserved byte-for-byte (comments, unknown directives, CRLF/LF,
  duplicates, disabled `*` lines).
- Every write requires explicit confirmation after showing file names, line diff and changed
  line count.
- Every write is backed up first (with manifest) under the per-user app-data directory, then the
  file is overwritten in place (same method as the official SmartSet app, the only one the
  firmware is known to accept), flushed, read back and byte-verified. No temp files are created
  on the v-Drive.
- If any step after the first device write fails (write, flush or read-back), the original files
  are put back from memory and the backup path is reported; the message says so if that failed. No network, no telemetry, no elevation, no firmware flashing.
- The GUI, TUI and CLI can be open at the same time. Only one of them writes at a time
  (`write.lock` in app-data), and a write is refused if the device file changed since it was
  loaded; reload and apply the edit again.
- If the app is killed mid-write, the lock stays. It is cleared automatically only when its
  own write had finished; otherwise you are told the last phase and backup, and can clear it
  with `kscfg-cli unlock --yes`, `L` then `y` in the TUI, or the GUI prompt once no other window is
  writing.
- Never modify an in-use keyboard configuration unless you have reviewed the diff and are
  prepared to reload/verify on the device.

## App data locations

- macOS: `~/Library/Application Support/kscfg/`
- Linux/BSD: `$XDG_CONFIG_HOME/kscfg/` or `~/.config/kscfg/`
- Windows XP+: `%APPDATA%\kscfg\`

Backups are under `<app-data>/backups/<timestamp>/`; `manifest.txt` records present/absent files
and checksums.

## CLI quick start

```sh
# read-only
./build/kscfg-cli devices
./build/kscfg-cli inspect --source /Volumes/ADV360 --profile 1
./build/kscfg-cli validate --source /Volumes/ADV360
./build/kscfg-cli view --source /Volumes/ADV360 --profile 1 --layer base

# edit with mandatory diff preview and confirmation
./build/kscfg-cli set-remap --source /Volumes/ADV360 --profile 1 \
  --layer base --position a --action b --dry-run
./build/kscfg-cli set-remap --source /Volumes/ADV360 --profile 1 \
  --layer base --position a --action b --yes
```

Other commands: `set-taphold`, `set-macro`, `disable`, `reset`, `disable-macro`, `set-led`,
`presets`, `preset`, `backups`, `restore`, `export`, `import`, `eject`. `set-setting` always
refuses: settings.txt is read-only, change the profile or lock on the keyboard instead.
Unknown options are refused, and `--dry-run` only works with commands that edit.
Run `./build/kscfg-cli --help`.

## The same words everywhere

The CLI, TUI and GUI call the same code, on every model and system:

| | CLI | TUI | GUI |
|---|---|---|---|
| The key does nothing (`[key]>[null]`) | `disable` | `x` | Disable key |
| Back to the default | `reset` | `d` | Reset key |
| Remove a macro | `disable-macro` | `M` | Remove macro |
| Eject the v-Drive after a write | `eject` | `e` | Eject |

Until December 2026 `disable` on the Advantage 360 did what `reset` does now; change scripts that
relied on it. On the Advantage 360 a reset or removed line stays in the file as a `*` comment; on the
other models it goes away, as in their official apps. A Savant Elite2 pedal has no default, so
both leave it unassigned (`[pedal]>`). A ZMK key is disabled by giving it the function `None`.

## TUI quick start

`./build/kscfg-tui [--source DIR] [--model ID]`: every SmartSet model. Without `--source` it opens the
first v-Drive it finds. Keyboard-first: arrows/j/k select key, p/P or Left/Right profile, Tab/1-5
layer, Enter searchable action picker, `d` default, `x` disable, t tap-and-hold, m/M set/remove macro,
`/` jump, b backups, u/r undo/redo, w review/confirm/write (j/k scroll the diff), e eject, f reload
from disk, v validation, ? help, q quit. Advantage 360 only: i LED, g settings, c presets, E/I
export/import, profile 0 (factory, read-only).

`./build/kscfg-tui --device PATH|ble:ID`: a ZMK Studio keyboard (`kscfg-cli zmk-ports` lists them).
Enter changes the selected key; the change is shown, confirmed, saved in the keyboard and read back.
Works on POSIX terminals (termios/ANSI) and Windows XP+ consoles (Win32 console API).

## GUI quick start

`./build/kscfg-gui [--source DIR]`: Open/Scan, Model/profile/layer selectors, the official
SmartSet keyboard artwork with each key's current action drawn on it (click a key to select it;
green text = custom, grey = not programmable) and a key list, searchable action catalogue,
Assign / Reset key / Disable key, tap-hold/macro/LED/settings editors, presets, backup restore as draft,
export/import, undo/redo, validation,
Write (review/confirm with progress/cancel, then the result with an Eject button). Keyboard
shortcuts: Ctrl+O Open, Ctrl+R Scan, Ctrl+F Find key, Ctrl+Z/Y Undo/Redo, Ctrl+S Write review,
F5 Validate, F1 About/help, F2 Presets, F3 Backups, Ctrl+E/I Export/Import. Tab/Shift+Tab move
focus, Enter/Space activate, Esc closes dialogs. Review shows files, line diff, expected backup
path, reload and safe-eject instructions; errors show failed step, backup hint and recovery.

The model is detected from the v-Drive label (ADV360, ADVANTAGE2, FS PRO, FS EDGE, FS EDGE RGB,
TKO, SE2) or its files. Freestyle and TKO v-Drives look the same on disk: if asked, pick the
model in the Model list and Open again. The artwork is read from `data/ui` next to the program
(or `Contents/Resources/data/ui` in the macOS app); without it the keys are drawn as outlines.

## Other SmartSet models

Advantage2, Freestyle Pro/Edge/Edge RGB, TKO and Savant Elite2 use the official apps' rules:

- Written: only the layout file of the chosen profile (`layouts/layoutN.txt`; Advantage2: the
  `active/` file named in `state.txt`; Savant Elite2: `active/pedals.txt`). Settings, lighting
  and firmware files are never written.
- Actions and key positions are checked against the official app's lists. Lines the app would
  not recognise are kept unchanged and reported as warnings.
- Limits enforced from the manuals: 10 tap-and-hold actions per layout; Freestyle 24 macros
  (100 with firmware 1.0.340+), Edge RGB/TKO 100 macros; 300 keystrokes per macro, 7,200 per
  layout.
- Advantage2 keypad keys such as `menu`, `play`, `kp0`..`kp9` are written without `kp-`, as
  the official app does.
- Macros: speed comes first (`s1`..`s9` then repeat `x1`..`x9` on Freestyle/TKO, `speed1`..
  `speed9` on Advantage2), then keys with optional `-`/`+` and delays `d001`..`d999` or `dran`.
  Modifier keys cannot trigger a macro. `{ }` (press/release marker) can be typed as is.
- Tap-and-hold follows the official rules: not on A-Z or 0-9 in the top layer, not on the
  same key in both layers, not on a macro trigger, at most 10 per profile. On Edge RGB and TKO
  a tap-and-hold key cannot trigger a macro either.
- Keys and actions are written in the official spelling whatever the case you type.
- Freestyle Pro, Edge, Edge RGB and TKO v-Drives have the same files. The model comes from the
  volume label or your choice; pick the right one, because key positions differ.
- Advantage2 opens the file named in `active/state.txt`; the name must contain `qwerty` or
  `dvorak`, as in the official app.
- A backup can only be restored to the model and profile it was taken from.
- Savant Elite2: Assign sets one action; Macro sets several (`-lctrl,c,+lctrl`).
- CLI: add `--model ID`, e.g. `kscfg-cli set-remap --model tko --source DIR --layer fn
  --position mute --action vol- --dry-run`.
- Not yet: lighting editing (Edge RGB/TKO), creating or removing macros with co-triggers.
- Not yet tested on these keyboards by the project. Keep the backup until you have checked the
  keys; restore it from Backups if something is wrong.

## macOS Gatekeeper / signing

Local builds are ad-hoc signed (or unsigned during development). If a downloaded release is
quarantined by Gatekeeper, right-click → Open or run
`xattr -dr com.apple.quarantine "/Applications/kscfg.app"`; verify the artifact
checksum from the release manifest first. Developer ID/notarization is optional on release
builders. Never disable Gatekeeper globally.

## Recovery

If a write fails or a conflict is reported:

1. Do not unplug the keyboard mid-write. Re-run `validate`/`inspect`.
2. Check the backup path printed in the error/status; backups are restorable as drafts via
   `backups`/`restore` (CLI), `b` (TUI), or Backups button (GUI).
3. On conflict (file changed on disk), use reload from disk to discard pending edits, or keep
   the draft and reapply after inspecting the external change.
4. If the transaction failed during write/read-back, the device may contain new content; the
   backup contains the previous bytes and is listed in the journal (`write.journal`).
   `kscfg-cli unlock` shows the last phase and backup.

## Known limitations

- macOS 10.6 x86_64: cross-built slice is included in the universal `.app` (verified on an
  actual SnowLeopard 10.6.8 VM); modern arm64 uses FLTK 1.4.5.
- Advantage360 Pro (ZMK Studio): the keymap can be read and changed one key at a time, with the
  "ZMK Studio" button in the GUI or with the CLI. Not tested on that keyboard yet. No flashing is
  ever performed.
  - Connect by USB, or by Bluetooth on macOS, Linux (BlueZ) and Windows 8 or later. For Bluetooth,
    pair the keyboard in the system settings first. macOS asks once for the Bluetooth permission.
  - The firmware must have ZMK Studio, and the keyboard answers only after you press its Studio
    unlock key.
  - `kscfg-cli zmk-ports` lists keyboards; the first column is the value for `--device`. Quote it
    on Windows.
  - `zmk-keymap --device D` shows every key, `zmk-behaviors --device D` what a key can do.
  - `zmk-set --device D --layer Base --position 0 --action lshf+a` changes a key press, and
    `--behavior "Layer-Tap" --param1 Fn --param2 spc` anything else. It shows the old and the new
    key and asks; `--dry-run` only shows them. The change is saved in the keyboard and read back.
    There is no backup file: to undo, set the old key that was shown.
  - Adding, removing and renaming layers is not implemented.
- Other SmartSet models: editing works in the GUI and CLI (see above) but has not been tested on
  that hardware; lighting editing for Edge RGB/TKO is not implemented.
- Advantage 360: reading, writing and restoring were tested on one real keyboard (firmware 1.0.80,
  macOS). On another firmware or system, start with `docs/testing/hardware-checklist.md`.
