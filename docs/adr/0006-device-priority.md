# ADR-0006: Device implementation priority

- Status: accepted (2026-12-20, owner go-ahead; closes D-06)
- Decider: project owner

## Context

The owner uses the wired Advantage 360 SmartSet; broad family support is required but must not
block a correct first backend.

## Decision

P1: Advantage 360 SmartSet (wired v-Drive). P2: Advantage2, Freestyle Pro/Edge/Edge RGB, TKO,
Savant Elite2 via declarative descriptors. P3: Advantage 360 Professional (wireless ZMK Studio).
No model is claimed supported until its descriptor, fixtures, and hardware checklist exist.

## Consequences

- UI capability gating comes from descriptors, never model-specific branches.
- Milestones M1-M2 target Adv360; M3 adds the SmartSet family; M4 adds ZMK Studio.
