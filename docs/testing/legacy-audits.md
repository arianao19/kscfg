# Legacy target build and binary audits

## macOS x86_64 10.6.8 (solved via cross-build + bundled SDK toolchain)

- Toolchain: host Apple clang 21 targeting `x86_64-apple-darwin10`, user-supplied MacOSX10.6.sdk
  (phracker/MacOSX-SDKs), `-stdlib=libstdc++`, minOS 10.6; `crt1.10.6.o` copied from the modern
  SDK; modern-clang Security header workaround in `compat/darwin10_sec.h`; FLTK 1.3.11 built
  static for 10.6 (`scripts/build/macos_x86_64_106.sh`).
- Audits: `vtool -show-build` reports `version 10.6`, `sdk 10.6` for CLI/TUI/GUI/tests;
  linked libraries are `/usr/lib/libstdc++.6.dylib` and `/usr/lib/libSystem.B.dylib`.
- Runtime proof on actual SnowLeopard 10.6.8 UTM disposable VM:
  - `tests/run`: 101 tests / 2854 checks / 0 failures.
  - GUI FLTK 1.3.11 x86_64 launched, loaded emulated ADV360 fixture, rendered keyboard/LEDs/action
    catalogue; CLI smoke script and readonly fixture passed by inspection.
- Universal macOS app: `dist/Kscfg.app` fat binary contains `x86_64 arm64`; ad-hoc
  signed (`codesign --verify --deep --strict`), arm64 minOS 27.2 slice smoke-tested on host;
  x86_64 slice 10.6 smoke-tested from the same build.

## Windows XP i686

- `scripts/build/win32_xp.sh`: MinGW-w64 `_WIN32_WINNT=0x0501`, static libgcc/libstdc++, FLTK
  1.3.11 static; PE32 i386.
- Import audit: only `KERNEL32.dll` and `msvcrt.dll` (no post-XP imports); DeviceIoControl/
  CreateFileW/GetFileAttributesW/MoveFileExW used.
- Actual XP Professional 5.1.2600 UTM clone (disposable) verified CLI inspect/edit/backup/
  validate, Win32 console TUI, FLTK GUI.

## Windows x64 modern

- MinGW-w64 x86_64 `_WIN32_WINNT=0x0601`: CLI, TUI, and FLTK 1.3.11 GUI built static (PE32+
  x86_64). No external runtime DLLs beyond system DLLs.

## Linux old/modern and BSD

- Old Linux: Debian 4.0 etch, glibc 2.3.6, GCC 4.1.2 C++98: 78/2430 tests + CLI/TUI + smoke.
- Modern Linux: Debian bookworm arm64: tests + CLI/TUI + smoke + Valgrind exit 0.
- FreeBSD 13.0 arm64 and OpenBSD 8.0 arm64 (UTM disposable VMs): tests + CLI/TUI + smoke pass.
- All POSIX targets link only libc/libm/libstdc++/libgcc/libpthread system baseline; release
  build scripts accept builder-supplied toolchains; no network runtime code.
