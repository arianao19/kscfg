# ADR-0007: settings.txt is read-only by default

- Status: accepted (2026-12-20, owner go-ahead; closes D-07)
- Decider: project owner

## Context

Advantage 360 SmartSet `settings/settings.txt` mixes firmware/model fields (`kbd_fw_r`, model)
with user settings (`profile`, `status`, `lock`). Firmware may rely on fields the app does not
understand.

## Decision

Treat `settings.txt` as read-only by default. Only an explicit Global Settings action may update
documented user keys, using line-preserving edits, confirmation, backup, and the standard write
transaction. Firmware/model fields and unknown lines are preserved byte-for-byte.

## Consequences

- Read/inspect/backup never mutate settings.txt.
- Any future writable key needs documentary evidence and tests.
