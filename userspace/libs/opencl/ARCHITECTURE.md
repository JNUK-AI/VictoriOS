# Dynamic OpenCL Backend Library (`opencl`) Architecture

This library loads `libOpenCL.so` via `POSIX` `dlopen` with zero link-time `SDK` dependency and embeds 127 modular `OpenCL` C 1.2 kernels.
It resides under `userspace/libs/opencl/` as an isolated hosted C++23 library with zero core OS back-dependencies.

## Component Flow

```mermaid
flowchart LR
    API["compute::Backend"] --> OCL["opencl::OpenCLBackend"]
    OCL --> Loader["dlopen ICD Loader"]
    OCL --> Sel["detectHardwareProfile"]
    Sel --> Gen["kernels/generic"]
    Sel --> Rdna4["kernels/amd/gfx1200"]
```

## Modules and Layout

| Path | Responsibility |
| :--- | :--- |
| `include/opencl/Loader.hpp`, `src/Loader.cpp` | Runtime `dlopen` function loader for `OpenCL` `ICD` symbols. |
| `include/opencl/Kernels.hpp`, `src/Kernels.cpp` | Hardware profile detection and embedded kernel selection. |
| `include/opencl/OpenCLBackend.hpp`, `src/OpenCLBackend*.cpp` | `compute::Backend` implementation for `OpenCL` queues, kernels, and buffers. |
| `cmake/EmbedKernels.cmake` | `CMake` script generating `EmbeddedKernels.hpp` at build time. |
| `kernels/generic/` | Portable `OpenCL` C 1.2 kernels (`Common.cl`, `Core.cl`, `Quant.cl`, `Qwen35.cl`). |
| `kernels/amd/gfx1200/RDNA4.cl` | `Wave32` and `WMMA` specialisation kernels for `AMD` `gfx1200`. |
| `tests/OpenCLTest.cpp` | Host `GTest` suite for offline loading and live oracle parity. |
| `models/sysml/OpenCLModel.sysml` | `SysML` v2 model and verification traces. |
| `verification/tla/OpenCLBackend.tla` | `TLA+` runtime and resource model with `OpenCLBackend.cfg`. |

## Requirements and Standards

| Requirement | Summary | Normative Source |
| :--- | :--- | :--- |
| `OCL-001` | Load `OpenCL` dynamically via `dlopen` with device and `VRAM` queries. | `POSIX`, `OpenCL` |
| `OCL-002` | Keep all 82 `generic` kernels strictly `OpenCL` 1.2 C99 portable. | `OpenCL` 1.2/3.0 |
| `OCL-003` | Release all `OpenCL` objects and the `dlopen` handle on destruction. | `OpenCL` 1.2/3.0 |
| `OCL-004` | Use hosted C++23 plus sibling `compute` with zero back-dependencies. | ISO/IEC 14882:2024 |
| `OCL-005` | Select `amd/gfx1200` overrides dynamically with `generic` fallback. | `AMD` `RDNA4` `ISA` |

## Formal Verification Invariants

- `ReadyRequiresProgramAndLibInv`: Ready state holds a loaded library and program.
- `ClosedReleasesAllInv`: Closed state releases every buffer and handle.

## Isolation Boundary

- Allowed dependencies: Sibling library `compute` (`userspace/libs/compute`) and `POSIX` `dlopen`.
- Forbidden imports: `victorios/`, `herald/`, `kernel/`, and `boot/` headers.
- Enforced automatically by `vanguard.py dag` and `sysml_verify`.

## Related Documents

- Overview: [README.md](README.md)
- Engineering Rules: [AGENTS.md](AGENTS.md)
- Root Architecture: [../../../ARCHITECTURE.md](../../../ARCHITECTURE.md)

## Sparse attention score storage

The backend checks the product of batch size, score stride and element size before it allocates scratch storage.
It reuses a sufficient buffer. For growth, it bounds rounding and releases its old reference before allocation.
Pending commands can retain the old storage. If allocation fails, the empty slot allows a later retry.
See [the storage report](../../../docs/reports/commits/2026-12-29-sparse-score-storage.md) for the limits of `OCL-003-28` and `OCL-003-29`.
