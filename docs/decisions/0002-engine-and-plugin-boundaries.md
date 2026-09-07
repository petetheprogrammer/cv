# ADR 0002: Bounded simulation first; external execution withheld

Date: 2026-09-07. Status: accepted.

## Context

The UI, capture and plugins must not block controller processing. USB presence is observable, while a supported Titan Two host protocol and device-side fail-safe are unestablished. Merely running Python in another process does not prevent its filesystem or network access.

## Decision

Implement a separate C++ engine thread, fixed controller state, immutable fixed-capacity linear graph, atomic control flags and a bounded SPSC UI snapshot queue. Execute only compiled-in simulation. Validate external manifests as metadata without loading entrypoints. Default future untrusted native/Python execution to supervised child processes plus explicit capability containment.

## Alternatives

A UI-timer controller loop risks stalls. Loading arbitrary native plugins in the GUI risks process-wide faults. Granting capabilities based only on JSON declarations cannot enforce isolation. Guessing Titan payloads from descriptors violates the clean-room boundary.

## Consequences

The useful simulation and discovery shell can ship locally now. Physical output, arbitrary plugin start, camera/audio access and network activity remain unavailable. Branching graph schedules, stale-frame watchdogs, general lifecycle state machines and process brokers are explicit later work. Current stop semantics apply only to simulated output.
