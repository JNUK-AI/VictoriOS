# HTTP/1.1 Subset Library (`http`)

HTTP/1.1 request framing inspector, parser, Bearer token extractor, and irreversible-commit response writer.

This component lives in **VictoriOS** under `userspace/libs/http/`.
It targets hosted C++23 (`ISO/IEC 14882:2024`) with zero third-party dependencies and zero back-dependencies.

## Scope

This library parses HTTP/1.1 requests, decodes bounded chunked bodies, blocks smuggling, and enforces irreversible header commits.

### Out of Scope

- HTTP/2 and HTTP/3 transport.
- Chunked trailers.
- `TLS` termination, proxies, and HTTP caching.

## Build and Test

Build and run the `GTest` suite from the VictoriOS repository root:

```bash
cmake -B build -G Ninja -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DCMAKE_C_COMPILER=/usr/bin/clang
cmake --build build --target http_tests
ctest --test-dir build -R "^http_tests$" --output-on-failure
```

Set `-DVICTORIOS_LIBS_BUILD_TESTS=OFF` when embedding this library in another `CMake` project without `GTest`.

## Dependencies

- None (C++23 standard library only).

## Documentation

- Architecture: [ARCHITECTURE.md](ARCHITECTURE.md)
- Engineering Rules: [AGENTS.md](AGENTS.md)
- `SysML` v2 Model: `models/sysml/`
- Formal Verification: `verification/`
