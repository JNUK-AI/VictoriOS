# Dynamic OpenCL Backend Library (`opencl`)

Runtime-loaded `OpenCL` 1.2/3.0 `compute::Backend` with embedded `generic` and `amd/gfx1200` `RDNA4` kernels.

This component lives in **VictoriOS** under `userspace/libs/opencl/`.
It targets hosted C++23 (`ISO/IEC 14882:2024`) with zero third-party dependencies and zero back-dependencies.

## Scope

This library loads `libOpenCL.so` via `POSIX` `dlopen` with zero link-time `SDK` dependency and embeds 127 modular `OpenCL` C 1.2 kernels.

### Out of Scope

- Link-time `OpenCL` `SDK` headers or libraries.
- Optional `OpenCL` 2.0/3.0-only extensions.
- `Apple` `Metal` backends.

## Build and Test

Build and run the `GTest` suite from the VictoriOS repository root:

```bash
cmake -B build -G Ninja -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DCMAKE_C_COMPILER=/usr/bin/clang
cmake --build build --target opencl_tests
ctest --test-dir build -R "^opencl_tests$" --output-on-failure
```

Set `-DVICTORIOS_LIBS_BUILD_TESTS=OFF` when embedding this library in another `CMake` project without `GTest`.

## Dependencies

- Sibling library `compute` (`userspace/libs/compute`) and `POSIX` `dlopen`.

## Documentation

- Architecture: [ARCHITECTURE.md](ARCHITECTURE.md)
- Engineering Rules: [AGENTS.md](AGENTS.md)
- `SysML` v2 Model: `models/sysml/`
- Formal Verification: `verification/`
