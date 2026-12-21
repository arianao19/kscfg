# ADR-0003: Tier 1 platform matrix

- Status: accepted (2026-12-20, owner go-ahead; closes D-03)
- Decider: project owner

## Context

Requirement: native Intel and arm64 macOS on macOS 27 "Golden Gate" (M6) without Rosetta, plus
deliberately old operating systems.

## Decision

Tier 1 (release-blocking): macOS arm64 (macOS 11+, verified on macOS 27 M6); macOS x86_64
10.6.8 built with the 10.6 SDK; Windows XP SP3 i686 and modern Windows x86_64; old Linux
(glibc 2.3.4+, X11) and modern x86_64 Linux; FreeBSD 13; OpenBSD 7. macOS ships one universal
app with arm64 and x86_64 slices verified individually. Builder supplies Apple/Microsoft SDKs
and legacy toolchains; never committed. Tier 2 optional: Linux arm64, NetBSD, DragonFly BSD,
Windows ARM64.

## Consequences

- Each legacy target needs a VM/toolchain proof in M0 before feature work claims it.
- Every release reports the measured test matrix; unverified targets are not claimed.
