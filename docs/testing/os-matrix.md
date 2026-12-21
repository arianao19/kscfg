# OS build/run matrix

What was built and run, and where. Anything not listed here was not verified.
Host: macOS arm64 (Apple Silicon), Docker 29.5.2. Builds are snapshots of the working tree at
the times below; later source edits need a rerun. Scripts: `scripts/build/README.md`.

## Built and run (2026-12-22)

| Target | Where built | Toolchain | FLTK | What ran | Result | Artifacts |
|---|---|---|---|---|---|---|
| Linux arm64 GUI + CLI | Docker `debian:trixie` (Debian 13, aarch64, native) | g++ 14.2.0 (Debian 14.2.0-19) | 1.4.5 static, X11 | `make cli` (C++03, `-Werror`): clean. GUI linked with FLTK's bundled PNG/JPEG/zlib, started under Xvfb once per model (Adv360, FS Edge, FS Pro, FS Edge RGB, TKO, Advantage2, SE2) on emulated v-Drives from `tests/fixtures`; each alive after 3 s, screenshot taken, then killed. `kscfg-cli presets` ran | pass | `build/linux-gui/` `screenshot-<model>.png`, `smoke.log` |
| Linux arm64 GUI + CLI | Docker `debian:bookworm-slim` (Debian 12, aarch64, native) | g++ 12.2.0 (Debian 12.2.0-14+deb12u1) | 1.4.5 static, X11 | Adv360 only, built before the multi-model GUI; not rerun since | pass (older build) | `build/linux-gui-bookworm/` kscfg-gui 7.3 MB, kscfg-cli 6.7 MB, `screenshot.png`, `smoke.log` |
| Windows XP i686 cli/tui/gui | Docker `debian:trixie` aarch64, cross | `i686-w64-mingw32-g++-posix` GCC 14 (posix threads), mingw-w64 12.0.0-5 | 1.3.11 static | `scripts/build/win32_xp.sh` unchanged with `MINGW_CXX=...-posix`; `-Werror` clean. PE subsystem 4.0; imports KERNEL32, msvcrt, USER32, GDI32, COMCTL32, ole32, SHELL32, ADVAPI32; no import from the non-XP API list in the script | build pass | `build/win32-xp/` cli 1.22 MB, tui 1.29 MB, gui 3.53 MB, `build.log` |
| Windows x64 cli/tui/gui (`_WIN32_WINNT=0x0601`) | Docker `debian:trixie` aarch64, cross | `x86_64-w64-mingw32-g++` GCC 14 (win32 threads) | 1.3.11 static | same sources/flags as `win32_xp.sh`; `-Werror` clean. PE subsystem 5.2; imports Vista+ condition-variable APIs (fine for the Win7 target) | build pass | `build/win64/` cli 1.07 MB, tui 1.12 MB, gui 3.56 MB, `build.log` |
| XP i686 .exe under Wine | Docker `debian:trixie` linux/amd64 (emulated) | Wine 10.0 (Debian 10.0~repack-6) | - | `kscfg-cli.exe presets` (exit 0, 5 presets), `kscfg-cli.exe unlock --app-data C:\tmp` (exit 0, `lock: none`), `kscfg-gui.exe --source C:\emu\ADV360` under Xvfb alive after 8 s + screenshot | pass | `build/win32-xp/wine.log`, `build/win32-xp/gui-wine.png` |
| x64 .exe under Wine | same | same | - | same three runs | pass | `build/win64/wine.log`, `build/win64/gui-wine.png` |

## Findings

- XP blocker found and avoided: Debian's default MinGW `g++` (win32 thread model, GCC 14) makes
  libstdc++ import `InitializeConditionVariable`, `WakeConditionVariable` and
  `WakeAllConditionVariable` (Vista+). An XP .exe built that way fails to start on XP. Building
  FLTK and the apps with `i686-w64-mingw32-g++-posix` removes those imports.
  `scripts/build/win32_xp.sh` defaults to plain `i686-w64-mingw32-g++`; on GCC 13+ hosts set
  `MINGW_CXX=i686-w64-mingw32-g++-posix` (the Docker script does).
- GUI layout: keys are drawn at the official app's positions over its keyboard images
  (`data/ui`), so the overlaps and clipped labels seen in the earlier hand-made layout are gone.
  Checked by screenshot on Linux (all seven models) and under Wine (Adv360).

## Not verified

- Real Windows of any version (XP SP3, 7, 10, 11). Wine implements Vista+ APIs whatever Windows
  version it reports, so the Wine runs do not prove the XP build loads on real XP. The import
  check is a heuristic list, not a full comparison against XP's DLL exports.
- `kscfg-tui.exe` was built but not run (Wine or Windows).
- Linux x86_64 binaries (only arm64 was built). Linux on real hardware or a real X server,
  Wayland sessions, HiDPI, distros other than Debian 12/13, glibc older than 2.36.
- Any GUI interaction beyond start-up and initial render (clicks, dialogs, Write, Scan, ZMK USB).
- Any real keyboard or mounted v-Drive; all runs used the fixture-based emulated v-Drive.
- macOS builds are outside these scripts (Makefile `gui` target / `macos_x86_64_106.sh`).
