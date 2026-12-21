# Build scripts

| Script | Host needs | Produces |
|---|---|---|
| `win32_xp.sh` | `i686-w64-mingw32-g++`, FLTK 1.3.11 cross build (`FLTK_SRC`, `FLTK_BUILD`) | `build/win32-xp/kscfg-{cli,tui,gui}.exe` |
| `macos_x86_64_106.sh` | see script header | legacy macOS x86_64 build |
| `linux_gui_docker.sh` | Docker | `build/linux-gui/` (or the outdir argument): `kscfg-gui`, `kscfg-cli`, `screenshot.png`, `smoke.log` |
| `win_gui_docker.sh` | Docker (amd64 emulation for the Wine stage) | `build/win32-xp/` and `build/win64/`: `kscfg-{cli,tui,gui}.exe`, `build.log`, `wine.log`, `gui-wine.png` |

## Docker scripts

Sources are streamed into the container as a tar on stdin and artifacts come back as a tar on
stdout. No bind mounts are used, because Docker Desktop on macOS cannot mount every host path
(external volumes, `/private/tmp`). Only `Makefile app core platform tests scripts` are sent.

FLTK is downloaded from GitHub inside the container and checked against the same SHA-256 pins
as `scripts/fetch-fltk.sh` (1.4.5 for Linux, 1.3.11 for Windows).

### Linux GUI

```sh
scripts/build/linux_gui_docker.sh                                   # debian:trixie
scripts/build/linux_gui_docker.sh debian:bookworm-slim build/linux-gui-bookworm
```

Builds FLTK 1.4.5 static (X11 only: no Wayland, GL, fluid, tests, Pango or Cairo), runs
`make cli` with the Makefile flags (C++03, `-Werror`), links `kscfg-gui` like the Makefile `gui`
target but with X11 libraries, then starts Xvfb, launches the GUI against an emulated
Advantage 360 v-Drive built from `tests/fixtures/adv360`, waits 3 s, screenshots the root window,
checks the process is still alive and kills it. Fails if the GUI exits early.

The binary is for the container's architecture (arm64 on Apple Silicon). For x86_64 pass a
platform through Docker, e.g. `DOCKER_DEFAULT_PLATFORM=linux/amd64` (slow under emulation).

### Windows

```sh
scripts/build/win_gui_docker.sh            # build + Wine smoke
scripts/build/win_gui_docker.sh --no-wine  # build only
```

Stage 1 (native container): cross-builds FLTK 1.3.11 static for i686 and x86_64, then
- XP i686: runs `win32_xp.sh` unchanged with `MINGW_CXX=i686-w64-mingw32-g++-posix`;
- x64: same sources and flags with `_WIN32_WINNT=0x0601`, default MinGW toolchain.

`build.log` lists, per .exe, the PE OS/subsystem version, imported DLLs, and any import from a
short list of APIs that Windows XP does not have.

Why `-posix` for XP: Debian's default MinGW `g++` (win32 thread model, GCC 14) makes libstdc++
import `InitializeConditionVariable`/`WakeConditionVariable`/`WakeAllConditionVariable`, which
only exist on Vista and newer, so XP would refuse to start the program. The posix model links
libwinpthread statically and has no such imports.

Stage 2 (`linux/amd64` container, Wine + Xvfb): runs `kscfg-cli.exe presets`,
`kscfg-cli.exe unlock --app-data C:\tmp` and starts `kscfg-gui.exe` for 8 s with a screenshot.
Wine implements Vista+ APIs regardless of the configured Windows version, so it does not
prove the XP build runs on real XP. Only a real XP SP3 machine or VM can do that.
