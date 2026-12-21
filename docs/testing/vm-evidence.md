# VM verification evidence (2026-12-20)

Safety: every VM was started from UTM with `--disposable` (`-snapshot` overlay) so guest changes
were discarded on stop. The XP VM was tested from a temporary clone because the test CD needed to
be swapped; the clone and temporary files were removed afterwards. Original VM disks/configs were
not edited. No Kinesis v-Drive/device was mounted or written during these runs.

## FreeBSD 13.0-RELEASE (arm64, UTM `FreeBSD13 Saakvm`, disposable)

- Guest: FreeBSD 13.0-RELEASE arm64, clang 11.0.1.
- Source copied to `/tmp/kinesis` via SSH (root key); built with C++03 flags and clang++.
- `tests`: 78 tests / 2430 checks / 0 failures.
- `kscfg-cli` and `kscfg-tui` built; `tests/cli_smoke.sh` passed (`cli smoke OK`).

## OpenBSD 8.0 (arm64, UTM `OpenBSD80 Saakvm`, disposable)

- Guest: OpenBSD 8.0 GENERIC.MP#122 arm64, OpenBSD clang 22.1.6.
- Source in `/root/kinesis`; built with C++03 flags and clang++.
- `tests`: 78 tests / 2430 checks / 0 failures.
- `kscfg-cli` and `kscfg-tui` built; `tests/cli_smoke.sh` passed (`cli smoke OK`).

## Windows XP (i386, UTM `XP Saakvm` clone, disposable)

- Guest: Microsoft Windows XP Professional 5.1.2600 (cmd banner), i386.
- Test ISO (`kscfg-cli.exe`, `kscfg-tui.exe`, `kscfg-gui.exe`, fixture, `test.bat`) mounted
  as CD; `test.bat` copied fixture to `C:\kinesis-test`.
- CLI on XP: `inspect` read Advantage 360 fixture (firmware 1.0.69, profile 1, 0 errors); 
  `set-remap` changed `[a]>[a][t&h200][lctr]` to `[a]>[b]`; wrote 1 file; backup created;
  `findstr` verification passed; `validate` reported `profile 1: OK`.
- TUI on XP: Win32 console front-end rendered profile/layer/key list, selected `caps`, status and
  key legend on a real XP console.
- GUI on XP: FLTK 1.3.11 Win32 build launched, loaded `C:\kinesis-test\fixture\dev`, showed the
  edited key `[a]>[b]`, profile/layer controls, and write/validate controls.

## Snow Leopard 10.6.8 (x86_64, UTM `Snow Leopard Saakvm`, disposable)

- VM booted to 10.6.8 desktop (`OS X 10.6.8` volume), Terminal usable; no `/Developer`, no
  `gcc/g++/make/clang` in the guest.
- Therefore 10.6 build/runtime proof remains pending: needs the 10.6 SDK/libstdc++ toolchain
  (host clang can emit an x86_64 10.6-targeted Mach-O but links libc++, which 10.6 lacks).

## Host (macOS 27.2.1 arm64, M6)

- `make check`: 78 tests / 2430 checks; ASan+UBSan clean; `make check-cli` OK; `make fuzz` 5000
  iterations clean; TUI PTY smoke; GUI arm64 smoke.
- Linux modern (arm64 Debian bookworm container) and old Linux (amd64 Debian 4.0 etch,
  glibc 2.3.6, GCC 4.1.2 C++98) both passed tests/CLI/TUI/smoke.
