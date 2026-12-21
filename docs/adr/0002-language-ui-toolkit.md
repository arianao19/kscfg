# ADR-0002: Portable C++03 subset and FLTK

- Status: accepted (2026-12-20, owner go-ahead; closes D-02)
- Decider: project owner

## Context

Targets span Windows XP, macOS 10.6 x86_64, old Linux glibc/X11, FreeBSD, OpenBSD, and modern
macOS arm64. No runtime or emulation layer is allowed, and Pascal is excluded.

## Decision

Implement core/app in a portable C++03 subset (valid under C++11 where modern FLTK requires it)
with no exceptions for control flow and no RTTI. Use FLTK 1.3.x for legacy targets and FLTK
1.4/1.5.x for modern targets against a shared API subset. Keep all OS-specific code behind
`platform/`; keep parsing/validation/writes behind `core/` (device descriptors included).

## Alternatives rejected

- Rust/Tauri/Go/Electron/Java/Python: old-OS and runtime/emulation constraints.
- Qt/wxWidgets/GTK single branch: no one branch spans XP and arm64 macOS; heavy dependency.
- Hand-written Win32/Cocoa/X11 widgets: ~3x UI code/testing; revisit only if FLTK fails a hard
  requirement.

## Consequences

- "Native" means native binary and OS integration, not native widget classes.
- Build matrix compiles both FLTK generations; app code stays within the shared API subset.
