# JSON Codec and Validator Library (`json`)

RFC 8259 `JSON` parser, compact serializer, 13-keyword Draft-07 schema validator, and byte-level constrained decoder.

This component lives in **VictoriOS** under `userspace/libs/json/`.
It targets hosted C++23 (`ISO/IEC 14882:2024`) with zero third-party dependencies and zero back-dependencies.

## Scope

This library parses and serialises `JSON` documents, validates Draft-07 subsets, and masks invalid tokens during constrained decoding.

### Out of Scope

- Remote Draft-07 `$ref` resolution.
- `JSON` Pointer and `JSON` Patch.
- `JSON5` syntax or comments.

## Build and Test

Build and run the `GTest` suite from the VictoriOS repository root:

```bash
cmake -B build -G Ninja -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DCMAKE_C_COMPILER=/usr/bin/clang
cmake --build build --target json_tests
ctest --test-dir build -R "^json_tests$" --output-on-failure
```

Set `-DVICTORIOS_LIBS_BUILD_TESTS=OFF` when embedding this library in another `CMake` project without `GTest`.

## Dependencies

- None (C++23 standard library only).

## Documentation

- [Assurance history evaluation (VO-01)](verification/VO-01.md)
- Architecture: [ARCHITECTURE.md](ARCHITECTURE.md)
- Engineering Rules: [AGENTS.md](AGENTS.md)
- `SysML` v2 Model: `models/sysml/`
- Formal Verification: `verification/`
