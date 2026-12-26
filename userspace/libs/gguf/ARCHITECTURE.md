# GGUF v3 Reader Library (`gguf`) Architecture

This library parses `GGUF` v3 headers and metadata, verifies tensor bounds, loads split shards, and decodes quantized tensor blocks.
It resides under `userspace/libs/gguf/` as an isolated hosted C++23 library with zero core OS back-dependencies.

## Component Flow

```mermaid
flowchart LR
    File["GGUF v3 Shards"] --> Map["MappedFile (mmap)"]
    Map --> Parse["FileView::parse"]
    Parse --> Shard["ShardedModel"]
    Parse --> Quant["Block Decoders"]
```

## Modules and Layout

| Path | Responsibility |
| :--- | :--- |
| `include/gguf/Types.hpp` | Version constants, block byte sizes, and tensor type enums. |
| `include/gguf/Reader.hpp`, `src/Reader.cpp` | Bounds-checked metadata and tensor table parser. |
| `include/gguf/MappedFile.hpp`, `src/MappedFile.cpp` | Read-only `RAII` wrapper around `POSIX` `mmap` and `munmap`. |
| `include/gguf/ShardedFile.hpp`, `src/ShardedFile.cpp` | Split-shard `GGUF` validator and unified tensor index. |
| `include/gguf/Quant.hpp`, `src/Quant.cpp` | `FP16`/`BF16` helpers and `Q4_0`/`Q8_0`/`Q4_K`/`Q5_K`/`Q6_K`/`IQ4` codecs. |
| `tests/GgufTest.cpp` | Host `GTest` suite for synthetic parsing, quant math, and sharding. |
| `models/sysml/GgufModel.sysml` | `SysML` v2 model and verification traces. |
| `verification/tla/GgufLoader.tla` | `TLA+` loader lifecycle model with `GgufLoader.cfg`. |
| `verification/fuzz/fuzz_gguf.cpp` | Bounded `libFuzzer` target for parser and block decoders. |

## Requirements and Standards

| Requirement | Summary | Normative Source |
| :--- | :--- | :--- |
| `GGUF-001` | Validate magic bytes, version 3, and typed little-endian metadata. | `GGUF` v3 |
| `GGUF-002` | Verify overflow-checked tensor bounds inside read-only `mmap` ranges. | `GGUF` v3, `POSIX` |
| `GGUF-003` | Define exact block layouts and decoders for quantized tensors. | `GGUF` v3 |
| `GGUF-004` | Use hosted C++23 and `POSIX` `mmap` with zero back-dependencies. | ISO/IEC 14882:2024 |
| `GGUF-005` | Load multi-shard `GGUF` v3 files with unified tensor lookup. | `GGUF` v3, `POSIX` |

## Formal Verification Invariants

- `ClosedUnmappedInv`: Closed loaders hold no live `mmap` region.
- `LoadedSoundnessInv`: Parsed tensors fit inside file bounds.
- `ReadyMappedInv`: Ready loaders keep a valid read-only mapping.

## Isolation Boundary

- Allowed dependencies: None (C++23 standard library and `POSIX` `mmap`).
- Forbidden imports: `victorios/`, `herald/`, `kernel/`, and `boot/` headers.
- Enforced automatically by `vanguard.py dag` and `sysml_verify`.

## Related Documents

- Overview: [README.md](README.md)
- Engineering Rules: [AGENTS.md](AGENTS.md)
- Root Architecture: [../../../ARCHITECTURE.md](../../../ARCHITECTURE.md)
