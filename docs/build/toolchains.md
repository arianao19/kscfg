# Build and toolchain matrix (draft)

Tier 1 target matrix and toolchain expectations. SDKs and legacy toolchains are supplied by the
builder; never commit Apple/Microsoft SDKs or toolchain bundles.

| Target | Build host / toolchain | FLTK | Notes |
|---|---|---|---|
| macOS arm64 (11+, verified macOS 27 M6) | Xcode CLT clang, modern SDK | 1.4.5+ (C++11 mode) | Native arm64; app sources remain C++03-clean |
| macOS x86_64 10.6.8 | 10.6 SDK + cross-clang or legacy Xcode | 1.3.11 (C++98 mode) | Universal `.app` combines with arm64 slice; verify per-slice minOS |
| Windows XP SP3 i686 | MinGW-w64 i686, `_WIN32_WINNT=0x0501` | 1.3.11 | Static libgcc/libstdc++; no post-XP imports |
| Windows x86_64 modern | MinGW-w64 x86_64 or MSVC | 1.4.5+ | Same source |
| Old Linux x86_64 (glibc 2.3.4+, X11) | old-glibc container/toolchain | 1.3.11 | Audit GLIBC/GLIBCXX symbol versions |
| Modern Linux x86_64 | distro clang/gcc | 1.4.5+ | X11 build for v1 |
| FreeBSD 13 x86_64 | native clang + X11 | 1.3.11 / 1.4.5+ | VM smoke |
| OpenBSD 7 x86_64 | native clang + X11 | 1.3.11 / 1.4.5+ | VM smoke |

Pinned dependencies: see `scripts/fetch-fltk.sh` (SHA-256). Core tests build with any C++03
compiler via `make check`.

## Host proof (2026-12-20)

- Environment: macOS 27.2.1 (26B131), arm64 Apple M6, Xcode CLT clang 21.0.0.
- Core + POSIX platform + TUI model + workspace: `make check` = 78 tests / 2430 checks / 0
  failures (also clean under ASan+UBSan); `make check-cli` = CLI smoke OK; `make fuzz` = 5000
  mutated iterations clean.
- Apps on host: `build/kscfg-cli`, `build/kscfg-tui` (PTY smoke verified), `build/kscfg-gui`
  (FLTK 1.4.5, arm64 Mach-O, minOS 27.2, starts/opens fixtures/auto-close exit 0), and
  `build/hello_fltk` proof.
- Modern Linux verification (Docker arm64 Debian bookworm, g++ C++03): `make check` 78/2430 pass,
  `make cli tui` build, `make check-cli` pass.
- Old Linux verification (Docker amd64 `debian/eol:etch` = Debian 4.0, glibc 2.3.6, GCC 4.1.2,
  C++98 mode, qemu-user): `make check` 78 tests / 2430 checks pass; `make cli tui` build;
  `make check-cli` passes inside the old-glibc userland. This meets the glibc 2.3.4+ baseline.
- Windows XP i686 cross-build (MinGW-w64 `_WIN32_WINNT=0x0501`, static libgcc/libstdc++):
  `kscfg-cli.exe`, `kscfg-tui.exe` (Win32 console API, no ANSI/VT), and `kscfg-gui.exe`
  (FLTK 1.3.11 static Win32 build) all compile. CLI imports only KERNEL32.dll + msvcrt.dll.
  CLI inspect/edit/backup and GUI launch were smoke-tested under Wine 8 (Xvfb); this is not an
  actual Windows XP boot test.
- UTM VMs (all disposable/snapshot, originals untouched; evidence `docs/testing/vm-evidence.md`):
  - FreeBSD 13.0 arm64: tests 78/2430, CLI/TUI build, CLI smoke pass.
  - OpenBSD 8.0 arm64: tests 78/2430, CLI/TUI build, CLI smoke pass.
  - Windows XP Professional 5.1.2600 (i386): CLI inspect/edit/backup/validate, Win32 console TUI,
    and FLTK GUI verified on the actual guest via test ISO; temp clone removed.
  - Snow Leopard 10.6.8 x86_64: boots and Terminal works, but guest has no Xcode/gcc/make/clang;
    build/runtime proof remains pending (host clang targets x86_64 10.6 but links libc++ which
    10.6 lacks).
- Still pending: macOS 10.6 build/run (10.6 SDK/libstdc++ or verified static runtime) and modern
  Windows x86_64; optional FreeBSD15/OpenBSD60 VM runs.
