# ADR-0005: Fully offline; no firmware flashing

- Status: accepted (2026-12-20, owner go-ahead; closes D-05)
- Decider: project owner

## Context

Old OSes lack modern TLS/updaters; the app edits local device files. Network features expand
attack surface and violate the reliability goal.

## Decision

No network code, telemetry, auto-update, or firmware download/flashing in v1. Firmware version
is read and official documentation/instructions are shown. Help links open in the OS browser
only after an explicit user action.

## Consequences

- Users download official firmware themselves.
- Diagnostic export is local, opt-in, and redacted by default.
