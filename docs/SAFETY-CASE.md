# Safety case

Each safety claim below points to the code and the automated test that backs it. Reads of real
Advantage 360 v-Drive files are verified. Writing was tested on one real Advantage 360 (firmware
1.0.80, macOS, 2026-12-22 and 2026-12-23): a remap on profile 9 was applied by the firmware and
then restored byte for byte; a layout and lighting write on profile 2 read back identical.

## What the app does to a device (and does not do)

- It only reads/writes plain text files on a USB mass-storage v-Drive. It never talks to firmware,
  never flashes, never opens a bootloader, never mounts/formats a volume, never runs as root.
- Opening a source, `inspect`, `validate`, `view`, `devices`, and `backups` are read-only. They do
  not create app-data directories or touch device files.
- A write happens only through the transaction engine, only after an operator sees a line diff,
  changed-line count, file list, backup path and reload instructions and explicitly confirms:
  CLI requires `--yes` (or a TTY prompt); TUI requires `w` then `y`; GUI requires Write then a
  confirmation dialog. `--dry-run` and `--read-only` never write.
- Default write scope is one profile: `layouts/layoutN.txt` + `lighting/ledN.txt` in one cycle.
  `settings/settings.txt` is never written (official 360 app parity; the guide says do not edit
  it); settings edits are refused with the keyboard shortcut to use instead.
- Firmware folders/files are never written. No network, telemetry, elevation, or auto-update.
- macOS eject may report an error (Apple's v-Drive quirk documented by Kinesis); close/reload the
  v-Drive from the keyboard instead of forcing unmounts.

## Data-preservation invariants (automated)

| Invariant | Evidence |
|---|---|
| Untouched lines preserved byte-for-byte (mixed EOL/BOM/unknown/CRLF/no final newline) | `tests/test_line_document.cpp`, `test_layout.cpp`, `test_fixtures.cpp` |
| Last enabled binding wins; `*` disables without deleting text | `tests/test_layout.cpp`, `test_fixtures.cpp` |
| Validation uses official Guide limits (100 macros, 500 keystrokes/macro, 7200 total macro tokens/layout, delays 1-999 ms, LED `[lay]`/`[lay3]`) | `tests/test_validate.cpp` |
| Backup exists before any replacement; backup collision gets unique suffix; old backups never overwritten | `tests/test_transaction*.cpp` |
| Backup→in-place write→fsync→read-back (official app write method, no temp files on the v-Drive); a failed write, flush or read-back restores already-written files and keeps the backup; a lock is only cleared when its own journal shows the write finished, so concurrent GUI/CLI writes never overlap; a device file changed since loading is a conflict | `tests/test_transaction.cpp` fault injection, `tests/test_legacy_workspace.cpp` two sessions |
| External file change becomes conflict, never silent overwrite | `tests/test_workspace.cpp` |
| Export cannot write inside the device root; import/restore are drafts only | `tests/test_workspace_ops.cpp` |
| Read-only commands make zero write/rename/remove/mkdir/fsync calls on a write-protected tree and create no app-data | `tests/readonly_smoke.sh` |
| Full emulated 9-profile workflow (edit/write/backup/restore/export/import/read-only/GUI smoke) | `make check-emulation` (`tests/emulation_smoke.sh`) |
| Parser/writer fuzz/property safety under ASan+UBSan | `make fuzz` (`fuzz/fuzz_driver`), `tests/test_property.cpp` |

## Platform/OS evidence

- macOS 27 arm64 host: 96 tests / 2802 checks; CLI/TUI/GUI built and smoke-tested.
- Linux modern (arm64 Debian) and old Linux (Debian 4.0 etch, glibc 2.3.6, GCC 4.1.2 C++98):
  tests/CLI/TUI/CLI smoke pass.
- FreeBSD 13.0 arm64 and OpenBSD 8.0 arm64 (UTM VMs, 2026-12-24): 142 tests / 4059 checks, CLI/TUI
  build and all three CLI smoke tests pass.
- Windows XP i686 real guest (UTM disposable clone + test ISO): CLI edit/backup/validate, Win32
  console TUI, FLTK GUI verified. Modern Windows x64 build remains open.

## Residual risks

- Read-back goes through the operating system and may be served from its cache. It proves the file
  was accepted, not that the keyboard stored it. Eject, re-open the v-Drive and check again.
- Real firmware behavior (macro playback, tap-and-hold timing, empty-file regeneration, LED
  electrical behavior) and USB/FAT timing/cache/eject quirks cannot be fully emulated.
- Other Kinesis models and Advantage360 Pro (ZMK Studio) have not been hardware-tested.
- A ZMK key change has no backup file. It is confirmed by the user, checked against the key that was
  shown, read back and only then saved; a failure puts the old key back or says that it could not.
- 10.6.8 is verified in a VM with a build made on a modern Mac, not on real hardware of that age.

## First use on a real keyboard

1. Open v-Drive with the keyboard hotkey; run only `inspect`, `validate`, `view` with
   `--app-data` in a temp dir. No writes, no eject.
2. Copy v-Drive read-only to a local folder (`cp -R /Volumes/ADV360 /tmp/adv360-snapshot`) and run
   all edit/write/backup/restore/export/import tests against the copy (`--source /tmp/...`).
3. Compare the copy's original files to the snapshot checksum; only after that consider a single
   tiny reversible edit on the real keyboard, with backup, diff review, read-back verify, and
   restore rehearsed on the copy first. Steps 1 and 2 are enough to use the app on local copies.
