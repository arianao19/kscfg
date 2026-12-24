# kscfg

Unofficial community editor for Kinesis SmartSet keyboards and pedals. Not affiliated with or
endorsed by Kinesis Corporation.

kscfg reads and writes the same v-Drive text files as the official SmartSet apps. It runs
offline, as a native program, on old and current macOS, Windows, Linux, FreeBSD and OpenBSD.

## Status

Pre-release.

- Advantage 360 SmartSet: reading, writing and restoring were tested on one real keyboard
  (firmware 1.0.80, macOS). The keyboard applied the written layout, and the restored file was
  byte-identical to the original.
- Advantage2, Freestyle Pro, Freestyle Edge, Freestyle Edge RGB, TKO and Savant Elite2: file
  formats, key positions, action tokens and limits follow the official SmartSet apps. None of
  them has been tested on hardware.
- Advantage 360 Professional (ZMK Studio): shows the keymap and changes keys, over USB and
  Bluetooth LE. Not tested on that keyboard. On Linux it was tested against real ZMK firmware
  running in a simulator ([`tests/zmk_emulation`](tests/zmk_emulation/run.sh)); Bluetooth on
  Windows only against a stand-in for the system library, on macOS only against a mouse.

Which builds were run on which systems: [`docs/testing/os-matrix.md`](docs/testing/os-matrix.md)
and [`docs/build/toolchains.md`](docs/build/toolchains.md). Design decisions:
[`docs/adr/`](docs/adr/).

## How writes work

- Lines you did not edit are kept byte for byte.
- Before a write the app shows a diff and asks for confirmation, then backs up the files. It
  writes in place like the official app (no temporary files on the v-Drive), reads the files
  back and compares them. If a step fails, the files it already wrote are restored.
- `settings/settings.txt` is never written, as in the official app. For the other models only
  the layout or pedal file is written; settings and lighting files are left alone.
- No network access, telemetry, elevated privileges or firmware flashing.

## Programs

- `kscfg-cli`: `devices`, `inspect`, `view`, `validate`, and edits (`set-remap`,
  `set-taphold`, `set-macro`, `disable`, `reset`, `set-led`, `preset`, `restore`) with `--dry-run` and
  `--yes`. Add `--model ID` for models other than the Advantage 360; Savant Elite2 uses
  `set-pedal`. See `kscfg-cli --help`.
- `kscfg-tui`: terminal interface for all models and for ZMK Studio keyboards (`--device`), on
  POSIX terminals and the Windows console, XP and later.
- `kscfg-gui`: FLTK window for all models, drawn on the keyboard images from the official app.
  Remap, tap-and-hold, macros, pedals, backups, undo/redo, validation and write. LEDs, presets
  and export/import are Advantage 360 only. Lighting for the Edge RGB and TKO cannot be edited.

User guide: [`docs/USER-GUIDE.md`](docs/USER-GUIDE.md).

## Building

The core is C++03 and needs only a compiler and GNU make (`gmake` on FreeBSD and OpenBSD).

```sh
make check          # unit tests
make cli check-cli  # CLI and its smoke tests
make tui check-tui  # terminal interface and its smoke test (needs python3)
make gui            # macOS only; run scripts/fetch-fltk.sh 1.4.5 first
make fuzz           # fuzz driver with ASan/UBSan
```

Scripts for macOS 10.6, Windows XP/x64 and the Linux GUI are in `scripts/build/`.

## License

GPL-3.0-or-later. See [`LICENSE`](LICENSE) and [`THIRD_PARTY.md`](THIRD_PARTY.md). The keyboard
images and key tables in `data/ui` come from the official SmartSet apps (GPL-3.0).
