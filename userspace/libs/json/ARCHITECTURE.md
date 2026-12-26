# JSON Codec and Validator Library (`json`) Architecture

This library parses and serialises `JSON` documents, validates Draft-07 subsets, and masks invalid tokens during constrained decoding.
It resides under `userspace/libs/json/` as an isolated hosted C++23 library with zero core OS back-dependencies.

## Component Flow

```mermaid
flowchart LR
    Input["UTF-8 Input"] --> Parser["Parser"]
    Parser --> Value["json::Value"]
    Value --> Serializer["Serializer"]
    Value --> Schema["Draft-07 Schema"]
    Schema --> Constraint["Constraint PDA"]
```

## Modules and Layout

| Path | Responsibility |
| :--- | :--- |
| `include/json/Value.hpp`, `src/Value.cpp` | Tagged `JSON` value tree with Draft-07 numeric equality. |
| `include/json/Parser.hpp`, `src/Parser.cpp` | Depth-bounded RFC 8259 parser with UTF-16 surrogate decoding. |
| `include/json/Serializer.hpp`, `src/Serializer.cpp` | Compact single-line serializer rejecting non-finite floats. |
| `include/json/Schema.hpp`, `src/Schema.cpp` | 13-keyword Draft-07 validator. |
| `include/json/Constraint.hpp`, `src/Constraint.cpp` | Incremental pushdown automaton (`PDA`) for constrained decoding. |
| `tests/JsonTest.cpp` | Host `GTest` suite for parsing, serialisation, schemas, and constraints. |
| `models/sysml/JsonModel.sysml` | `SysML` v2 model and verification traces. |
| `verification/tla/JsonCodec.tla` | `TLA+` codec safety specification with `JsonCodec.cfg`. |
| `verification/tla/JsonConstraint.tla` | `TLA+` constrained decoding specification with `JsonConstraint.cfg`. |
| `verification/fuzz/fuzz_json.cpp` | Bounded `libFuzzer` target for parse-serialise round trips. |

## Requirements and Standards

| Requirement | Summary | Normative Source |
| :--- | :--- | :--- |
| `JSON-001` | Parse valid RFC 8259 UTF-8 `JSON` and reject malformed input. | RFC 8259 Section 2, 6, 7, 8 |
| `JSON-002` | Emit compact single-line `JSON` and reject non-finite numbers. | RFC 8259 Section 6, 7 |
| `JSON-003` | Enforce the 13 Draft-07 validation keywords used by schemas. | `JSON` Schema Draft-07 |
| `JSON-004` | Use hosted C++23 and the standard library with zero back-dependencies. | ISO/IEC 14882:2024 |
| `JSON-005` | Constrain token decoding byte-by-byte and gate `EOS` on completeness. | RFC 8259, Draft-07 |

## Formal Verification Invariants

- `AcceptedSoundnessInv`: Accepted inputs satisfy grammar and depth limits.
- `EosSoundnessInv`: `EOS` is allowed only on complete root values.
- `NeverDeadWhileMaskedInv`: Valid masked states always retain a legal byte.

## Isolation Boundary

- Allowed dependencies: None (C++23 standard library only).
- Forbidden imports: `victorios/`, `herald/`, `kernel/`, and `boot/` headers.
- Enforced automatically by `vanguard.py dag` and `sysml_verify`.

## Related Documents

- Overview: [README.md](README.md)
- Engineering Rules: [AGENTS.md](AGENTS.md)
- Root Architecture: [../../../ARCHITECTURE.md](../../../ARCHITECTURE.md)
