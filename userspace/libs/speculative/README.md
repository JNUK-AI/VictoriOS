# Draftless Speculative Proposer Library (`speculative`)

Memory-bounded draftless speculative token proposers using Suffix Automaton (`SAM`), Prompt Lookup Decoding (`PLD`), and n-gram lookup.

This component lives in **VictoriOS** under `userspace/libs/speculative/`.
It targets hosted C++23 (`ISO/IEC 14882:2024`) with zero third-party dependencies and zero back-dependencies.

## Scope

This library indexes committed token histories under strict memory caps and proposes continuation drafts for greedy verification.

### Out of Scope

- Learned neural draft models.
- Stochastic rejection sampling over n-grams.
- Unbounded persistent prompt indexes.

## Build and Test

Build and run the `GTest` suite from the VictoriOS repository root:

```bash
cmake -B build -G Ninja -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DCMAKE_C_COMPILER=/usr/bin/clang
cmake --build build --target speculative_tests
ctest --test-dir build -R "^speculative_tests$" --output-on-failure
```

Set `-DVICTORIOS_LIBS_BUILD_TESTS=OFF` when embedding this library in another `CMake` project without `GTest`.

## Dependencies

- None (C++23 standard library only).

## Documentation

- Architecture: [ARCHITECTURE.md](ARCHITECTURE.md)
- Engineering Rules: [AGENTS.md](AGENTS.md)
- `SysML` v2 Model: `models/sysml/`
- Formal Verification: `verification/`
