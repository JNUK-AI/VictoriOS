# Compute HAL and CPU Backend Library (`compute`)

Pluggable `Compute::Backend` hardware abstraction layer (`HAL`) and three-tier C++23 `CPU` reference backend.

This component lives in **VictoriOS** under `userspace/libs/compute/`.
It targets hosted C++23 (`ISO/IEC 14882:2024`) with zero third-party dependencies and zero back-dependencies.

## Scope

This library defines device-neutral tensor buffers and operators, and implements `generic`, `x86_64/generic` `SSE2`, and `amd/zen3` `AVX2`/`FMA3`/`F16C` kernels.

### Out of Scope

- Vendor `GPU` drivers.
- Multi-node distributed scheduling.
- Link-time external math libraries.

## Build and Test

Build and run the `GTest` suite from the VictoriOS repository root:

```bash
cmake -B build -G Ninja -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DCMAKE_C_COMPILER=/usr/bin/clang
cmake --build build --target compute_tests
ctest --test-dir build -R "^compute_tests$" --output-on-failure
```

Set `-DVICTORIOS_LIBS_BUILD_TESTS=OFF` when embedding this library in another `CMake` project without `GTest`.

## Dependencies

- Sibling library `gguf` (`userspace/libs/gguf`).

## Documentation

- Architecture: [ARCHITECTURE.md](ARCHITECTURE.md)
- Engineering Rules: [AGENTS.md](AGENTS.md)
- `SysML` v2 Model: `models/sysml/`
- Formal Verification: `verification/`
