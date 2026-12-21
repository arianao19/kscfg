# ADR-0001: License GPL-3.0-or-later

- Status: accepted (2026-12-20, owner go-ahead; closes D-01)
- Decider: project owner

## Context

The official SmartSetApps source and smartset-web are GPL-3.0. The editor must be able to
reuse verified tables/rules and remain compatible with the upstream ecosystem.

## Decision

License the project GPL-3.0-or-later. Every new source file carries an SPDX header. Third-party
MIT reference data is attributed in `THIRD_PARTY.md` and its license file.

## Consequences

- Derived work stays open; redistribution must satisfy GPL-3.0-or-later.
- Clean-room MIT alternative is rejected to avoid slowing verified format porting.
