# Draftless Speculative Proposer Library (`speculative`) Architecture

This library indexes committed token histories under strict memory caps and proposes continuation drafts for greedy verification.
It resides under `userspace/libs/speculative/` as an isolated hosted C++23 library with zero core OS back-dependencies.

## Component Flow

```mermaid
flowchart LR
    Committed["Committed Tokens"] --> Observe["observe()"]
    Observe --> Index["Bounded Index / SAM"]
    Index --> Propose["propose(k)"]
    Propose --> Verify["Target Greedy Verify"]
```

## Modules and Layout

| Path | Responsibility |
| :--- | :--- |
| `include/speculative/NgramProposer.hpp` | Strategy enums, config clamping, stats, and `NgramProposer` API. |
| `src/NgramProposer.cpp` | `ngram-simple`, `ngram-map-k`, and online `SAM`/`PLD` engines. |
| `tests/SpeculativeTest.cpp` | Host `GTest` suite for bounds, recency, stats, and parity. |
| `models/sysml/SpeculativeModel.sysml` | `SysML` v2 model and verification traces. |
| `verification/tla/NgramProposer.tla` | `TLA+` rollback and greedy-parity model with `NgramProposer.cfg`. |

## Requirements and Standards

| Requirement | Summary | Normative Source |
| :--- | :--- | :--- |
| `SPEC-001` | Bound index memory and index only positions with a follower token. | `SAM` / `PLD` |
| `SPEC-002` | Emit confirmed greedy tokens and keep zero-refeed exact rollback. | `SAM` / `PLD` |
| `SPEC-003` | Use hosted C++23 and the standard library with zero back-dependencies. | ISO/IEC 14882:2024 |

## Formal Verification Invariants

- `StateCountBoundedInv`: Index entries and `SAM` states obey caps.
- `CommittedAlignmentInv`: The proposer observes only committed tokens.
- `RollbackExactnessInv`: Mismatch restores the exact accepted prefix.

## Isolation Boundary

- Allowed dependencies: None (C++23 standard library only).
- Forbidden imports: `victorios/`, `herald/`, `kernel/`, and `boot/` headers.
- Enforced automatically by `vanguard.py dag` and `sysml_verify`.

## Related Documents

- Overview: [README.md](README.md)
- Engineering Rules: [AGENTS.md](AGENTS.md)
- Root Architecture: [../../../ARCHITECTURE.md](../../../ARCHITECTURE.md)
