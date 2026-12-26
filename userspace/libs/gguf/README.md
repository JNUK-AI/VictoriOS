# GGUF v3 Reader Library (`gguf`)

Read-only `GGUF` v3 binary parser, `POSIX` `mmap` wrapper, sharded model loader, and quantized block decoders.

This component lives in **VictoriOS** under `userspace/libs/gguf/`.
It targets hosted C++23 (`ISO/IEC 14882:2024`) with zero third-party dependencies and zero back-dependencies.

## Scope

This library parses `GGUF` v3 headers and metadata, verifies tensor bounds, loads split shards, and decodes quantized tensor blocks.

### Out of Scope

- `GGUF` v1 and v2 formats.
- `GGUF` file writing or conversion.
- Non-supported quantization formats.

## Build and Test

Build and run the `GTest` suite from the VictoriOS repository root:

```bash
cmake -B build -G Ninja -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DCMAKE_C_COMPILER=/usr/bin/clang
cmake --build build --target gguf_tests
ctest --test-dir build -R "^gguf_tests$" --output-on-failure
```

Set `-DVICTORIOS_LIBS_BUILD_TESTS=OFF` when embedding this library in another `CMake` project without `GTest`.

## Dependencies

- None (C++23 standard library and `POSIX` `mmap`).

## Documentation

- Architecture: [ARCHITECTURE.md](ARCHITECTURE.md)
- Engineering Rules: [AGENTS.md](AGENTS.md)
- `SysML` v2 Model: `models/sysml/`
- Formal Verification: `verification/`
