# ADR-0004: Wireless models use a ZMK Studio backend

- Status: accepted (2026-12-20, owner go-ahead; closes D-04)
- Decider: project owner

## Context

Advantage 360 SmartSet is wired and uses a v-Drive. The wireless programmable model is the
Advantage 360 Professional (ZMK firmware); Kinesis replaced the old web keymap editor with
Clique, a runtime ZMK Studio editor.

## Decision

Support the Advantage 360 Professional through a separate ZMK Studio protocol backend behind
the common core model/transaction boundary. Support USB HID on every Tier 1 OS that has native
HID (XP+, macOS 10.6+, Linux/BSD). Support BLE only where the OS provides a usable native BLE
stack and report it as unavailable; old OSes remain USB-only. Never flash firmware.

## Consequences

- No BLE promise on XP/Snow Leopard; UX documents transport availability.
- Protocol fixtures and a real-hardware spike gate the wireless milestone.
