# BPE Tokeniser Library (`tokenizer`) Architecture

This library loads `GGUF` v3 vocabularies, preserves special control tokens verbatim, performs lossless UTF-8 round trips, and formats ChatML turns.
It resides under `userspace/libs/tokenizer/` as an isolated hosted C++23 library with zero core OS back-dependencies.

## Component Flow

```mermaid
flowchart LR
    Gguf["GGUF Metadata"] --> Load["fromGguf / fromVocabulary"]
    Load --> Special["Special Token Match"]
    Special --> PreTok["Qwen3.5/Qwen4 Pre-Tokenize"]
    PreTok --> Merge["BPE Merge Loop"]
    PreTok -->|ignore_merges| Ids["Token IDs"]
    Merge --> Ids
    Ids --> Decode["UTF-8 Decode"]
```

## Modules and Layout

| Path | Responsibility |
| :--- | :--- |
| `include/tokenizer/BpeTokenizer.hpp` | Public tokeniser API, error codes, and ChatML turn types. |
| `src/BpeTokenizer.cpp` | Vocabulary loader, `tokenizer.ggml.pre` handling, Qwen3.5/Qwen4 pre-tokeniser, `ignore_merges` lookup, byte mapping, merge loop, and ChatML formatters. |
| `tests/TokenizerTest.cpp` | Host `GTest` suite for synthetic `BPE`, `ignore_merges`, and live Qwen3.5/Qwen4 model checks. |
| `models/sysml/TokenizerModel.sysml` | `SysML` v2 model and verification traces. |
| `verification/tla/BpeTokenizer.tla` | `TLA+` merge and round-trip model with `BpeTokenizer.cfg`. |

## Requirements and Standards

| Requirement | Summary | Normative Source |
| :--- | :--- | :--- |
| `TOK-001` | Load tokens, types, merge ranks, `tokenizer.ggml.pre`, and stop IDs from `GGUF` metadata. | `GGUF` v3 |
| `TOK-002` | Match control and user-defined special tokens verbatim. | `GGUF` v3 |
| `TOK-003` | Apply Qwen3.5/Qwen4 pre-tokenization, `qwen4` `ignore_merges` lookup, finite `BPE` merges, and lossless UTF-8 round trips. | RFC 3629 |
| `TOK-004` | Use hosted C++23 plus sibling `gguf` with zero back-dependencies. | ISO/IEC 14882:2024 |

## Formal Verification Invariants

- `SpecialTokenPreservedInv`: Control tokens never split under merges.
- `ValidTokenIdsInv`: Emitted token IDs stay inside vocabulary bounds.
- `RoundTripLosslessInv`: Decode restores encoded UTF-8 byte sequences.

## Isolation Boundary

- Allowed dependencies: Sibling library `gguf` (`userspace/libs/gguf`).
- Forbidden imports: `victorios/`, `herald/`, `kernel/`, and `boot/` headers.
- Enforced automatically by `vanguard.py dag` and `sysml_verify`.

## Related Documents

- Overview: [README.md](README.md)
- Engineering Rules: [AGENTS.md](AGENTS.md)
- Root Architecture: [../../../ARCHITECTURE.md](../../../ARCHITECTURE.md)
