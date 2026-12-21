# ADR-0008: Project identity

- Status: accepted (2026-12-20, owner go-ahead; closes D-08)
- Decider: project owner

## Context

The project is an unofficial community editor; it must not imply Kinesis affiliation.

## Decision

Working repository/tool name: `kscfg`; app bundle/display name: kscfg (renamed 2026-12-21 from an earlier Kinesis-containing working title to avoid trademark confusion). (binary/app display name finalized before first
release). Every user-facing About/README states "Unofficial, not affiliated with Kinesis
Corporation." No Kinesis logos are used as project branding.

## Consequences

- Packaging metadata carries the disclaimer and source/license links.
- Renaming the display name later is a packaging/branding change, not an architecture change.
