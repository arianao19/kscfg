# Release engineering and verification audit

## Artifact manifest

`scripts/release_manifest.sh [out]` writes SHA-256 checksums for source files and available build
artifacts (`build/kscfg-cli`, `build/kscfg-tui`, `build/kscfg-gui`) plus recorded toolchain.
`make` clean builds are warning-free (`-Wall -Wextra -Wpedantic -Werror -Wshadow -Wconversion`,
`-fno-exceptions -fno-rtti`) under C++03.

## Packaging

- macOS universal app bundle: `scripts/package_macos.sh` + `scripts/build/macos_x86_64_106.sh` →
  `dist/Kscfg.app` (fat `x86_64 arm64`, ad-hoc signed, `codesign --verify --deep
  --strict`; x86_64 slice minOS 10.6/sdk 10.6 tested on actual SnowLeopard 10.6.8 VM; arm64
  slice minOS 27.2 smoke-tested on host).
- Windows XP i686: `scripts/build/win32_xp.sh` builds CLI/TUI/GUI with MinGW-w64
  `_WIN32_WINNT=0x0501`, static libgcc/libstdc++, FLTK 1.3.11 static.
- Windows x64 modern: CLI, TUI, and FLTK 1.3.11 GUI (`kscfg-gui-x64.exe`, 3.5 MB static)
  cross-compiled with `x86_64-w64-mingw32-g++` `_WIN32_WINNT=0x0601`.
- Release staging: `scripts/package_release.sh` builds host CLI/TUI/GUI, packages the universal
  `.app` with LICENSE/THIRD_PARTY/README/USER-GUIDE/SAFETY-CASE/ACCESSIBILITY resources, verifies
  runtime dylibs are system-only, stages `dist/kscfg-0.2.0-macos-universal/` (+ zip when `zip`
  exists), and `scripts/release_manifest.sh` refreshes SHA-256 checksums.
- macOS x86_64 10.6.8: cross-compiled with user-supplied 10.6 SDK + libstdc++ and FLTK 1.3.11;
  144 tests/4100 checks + GUI verified inside SnowLeopard 10.6.8 UTM VM.
- Linux/BSD: source builds (Makefile) with POSIX platform; verified in modern Debian and old
  Debian 4.0 etch (glibc 2.3.6, GCC 4.1.2 C++98), FreeBSD 13.0 and OpenBSD 8.0 VMs.

## Verification matrix (last run)

| Target | Evidence |
|---|---|
| macOS 27 arm64 host | 100 tests / 2845 checks, ASan+UBSan clean, fuzz 50000, CLI/read-only/emulation smokes, GUI smoke, clang static analyzer clean |
| Linux modern arm64 (Debian bookworm container) | tests + CLI/TUI + CLI smoke + emulation |
| Old Linux x86_64 (Debian 4.0 etch, glibc 2.3.6, GCC 4.1.2 C++98) | tests 78/2430 + CLI/TUI + smoke |
| FreeBSD 13.0 arm64 VM (disposable) | tests + CLI/TUI + smoke |
| OpenBSD 8.0 arm64 VM (disposable) | tests + CLI/TUI + smoke |
| Windows XP i686 (actual UTM guest, disposable clone) | CLI inspect/edit/backup/validate, TUI, GUI verified |
| Snow Leopard 10.6.8 VM (disposable) | cross-built x86_64 slice: 144 tests/4100 checks, CLI/TUI, GUI launched on actual 10.6.8 |
| Kinesis hardware | Advantage 360 SmartSet, firmware 1.0.80, macOS: write, firmware reload and restore done (2026-12-22/23). Other models: not performed; checklist in `docs/testing/hardware-checklist.md` |

## Release gates (remaining)

- Hardware-only: live serial/BLE ZMK verification, non-Adv360 hardware checklists. Tier 1 software packaging and conformance evidence are tracked
  in `dist/`, `docs/ACCESSIBILITY.md`, and `docs/testing/platform-conformance.md`.
- No real keyboard is modified during CI/emulation; hardware writes require explicit owner
  approval and `docs/SAFETY-CASE.md` bring-up sequence.
