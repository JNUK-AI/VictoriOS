# SSE Encoder Library (`sse`) Architecture

This library formats single-line `data: <payload>\n\n` frames and enforces monotonic stream closure with `data: [DONE]\n\n`.
It resides under `userspace/libs/sse/` as an isolated hosted C++23 library with zero core OS back-dependencies.

## Component Flow

```mermaid
flowchart LR
    Caller["Streaming Caller"] --> Format["formatDataFrame"]
    Caller --> Enc["StreamEncoder"]
    Enc --> Open["Open"]
    Open --> Finalized["Finalized"]
    Finalized --> Closed["Closed ([DONE])"]
```

## Modules and Layout

| Path | Responsibility |
| :--- | :--- |
| `include/sse/SSEEncoder.hpp` | Public constants, error enums, `formatDataFrame`, and `StreamEncoder`. |
| `src/SSEEncoder.cpp` | Frame validation, error strings, and monotonic lifecycle transitions. |
| `tests/SSEEncoderTest.cpp` | Host `GTest` suite for framing, lifecycle, and atomic finish. |
| `models/sysml/SSEModel.sysml` | `SysML` v2 types, requirements, structural block, and verification traces. |
| `verification/tla/SSEEncoder.tla` | `TLA+` state-machine specification with `SSEEncoder.cfg` for `TLC`. |
| `verification/fuzz/fuzz_sse.cpp` | Bounded `libFuzzer` target for framing and state invariants. |

## Requirements and Standards

| Requirement | Summary | Normative Source |
| :--- | :--- | :--- |
| `SSE-001` | Format single-line frames without empty payloads, CR, or LF characters. | `WHATWG` HTML 9.2.6, OpenAI API |
| `SSE-002` | Close streams only after a final chunk and `data: [DONE]\n\n`. | OpenAI API, `WHATWG` HTML 9.2.6 |
| `SSE-003` | Expose no HTTP error-status reset after streaming starts. | RFC 9112 Section 6 |
| `SSE-004` | Use hosted C++23 and the standard library with zero back-dependencies. | ISO/IEC 14882:2024 |

## Formal Verification Invariants

- `DoneOnlyLastInv`: The `[DONE]` marker appears only as the last frame.
- `NoChunkAfterFinalInv`: No delta chunk follows the final chunk.
- `ClosedImpliesDoneInv`: Closed streams always emit `[DONE]`.

## Isolation Boundary

- Allowed dependencies: None (C++23 standard library only).
- Forbidden imports: `victorios/`, `herald/`, `kernel/`, and `boot/` headers.
- Enforced automatically by `vanguard.py dag` and `sysml_verify`.

## Related Documents

- Overview: [README.md](README.md)
- Engineering Rules: [AGENTS.md](AGENTS.md)
- Root Architecture: [../../../ARCHITECTURE.md](../../../ARCHITECTURE.md)
