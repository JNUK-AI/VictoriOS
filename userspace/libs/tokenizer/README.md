# BPE Tokeniser Library (`tokenizer`)

GPT-2 byte-level Byte-Pair Encoding (`BPE`) tokeniser and ChatML prompt formatter backed by `GGUF` metadata.

This component lives in **VictoriOS** under `userspace/libs/tokenizer/`.
It targets hosted C++23 (`ISO/IEC 14882:2024`) with zero third-party dependencies and zero back-dependencies.

## Scope

This library loads `GGUF` v3 vocabularies, preserves special control tokens verbatim, applies Qwen3.5/Qwen4 pre-tokenization with `qwen4` `ignore_merges`, and formats ChatML turns.

### Out of Scope

- Tokeniser training or merge learning.
- SentencePiece or non-`GGUF` tokeniser formats.
- Network vocabulary downloads.

## Build and Test

Build and run the `GTest` suite from the VictoriOS repository root:

```bash
cmake -B build -G Ninja -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DCMAKE_C_COMPILER=/usr/bin/clang
cmake --build build --target tokenizer_tests
ctest --test-dir build -R "^tokenizer_tests$" --output-on-failure
```

Set `-DVICTORIOS_LIBS_BUILD_TESTS=OFF` when embedding this library in another `CMake` project without `GTest`.

## Dependencies

- Sibling library `gguf` (`userspace/libs/gguf`).

## Documentation

- Architecture: [ARCHITECTURE.md](ARCHITECTURE.md)
- Engineering Rules: [AGENTS.md](AGENTS.md)
- `SysML` v2 Model: `models/sysml/`
- Formal Verification: `verification/`
