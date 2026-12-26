# SSE Encoder Library (`sse`)

Outbound Server-Sent Events (`SSE`) frame encoder for streaming text/event-stream responses.

This component lives in **VictoriOS** under `userspace/libs/sse/`.
It targets hosted C++23 (`ISO/IEC 14882:2024`) with zero third-party dependencies and zero back-dependencies.

## Scope

This library formats single-line `data: <payload>\n\n` frames and enforces monotonic stream closure with `data: [DONE]\n\n`.

### Out of Scope

- Client-side `SSE` parsing.
- `Last-Event-ID` reconnection state.
- `event:` and `retry:` control fields.

## Build and Test

Build and run the `GTest` suite from the VictoriOS repository root:

```bash
cmake -B build -G Ninja -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DCMAKE_C_COMPILER=/usr/bin/clang
cmake --build build --target sse_tests
ctest --test-dir build -R "^sse_tests$" --output-on-failure
```

Set `-DVICTORIOS_LIBS_BUILD_TESTS=OFF` when embedding this library in another `CMake` project without `GTest`.

## Dependencies

- None (C++23 standard library only).

## Documentation

- Architecture: [ARCHITECTURE.md](ARCHITECTURE.md)
- Engineering Rules: [AGENTS.md](AGENTS.md)
- `SysML` v2 Model: `models/sysml/`
- Formal Verification: `verification/`
