# Compute HAL and CPU Backend Library (`compute`) Architecture

This library defines device-neutral tensor buffers and operators, and implements `generic`, `x86_64/generic` `SSE2`, and `amd/zen3` `AVX2`/`FMA3`/`F16C` kernels.
It resides under `userspace/libs/compute/` as an isolated hosted C++23 library with zero core OS back-dependencies.

## Component Flow

```mermaid
flowchart LR
    API["Compute::Backend"] --> CPU["CpuBackend"]
    CPU --> Gen["kernels/generic"]
    CPU --> X64["kernels/x86_64/generic"]
    CPU --> Zen3["kernels/amd/zen3"]
```

## Modules and Layout

| Path | Responsibility |
| :--- | :--- |
| `include/compute/Backend.hpp` | Abstract `Compute::Backend` interface, buffer handles, and op specs. |
| `include/compute/CpuBackend.hpp`, `src/CpuBackend.cpp` | Host `CPU` backend with runtime `CPUID`/`XGETBV` dispatch. |
| `include/compute/HostQuant.hpp` | Quantized host dot-product dispatch declarations. |
| `kernels/generic/` | Portable C++23 scalar reference kernels and `qwen/qwen35/` ops. |
| `kernels/x86_64/generic/` | Baseline `SSE2` kernels and hybrid spin/sleep `ThreadPool`. |
| `kernels/amd/zen3/` | `AVX2`/`FMA3`/`F16C` kernels compiled per-file with `SIMD` flags. |
| `tests/ComputeTest.cpp` | Host `GTest` suite with 3-way kernel profile parity tests. |
| `models/sysml/ComputeModel.sysml` | `SysML` v2 model and verification traces. |
| `verification/tla/ComputeBackend.tla` | `TLA+` buffer lifecycle model with `ComputeBackend.cfg`. |

## Requirements and Standards

| Requirement | Summary | Normative Source |
| :--- | :--- | :--- |
| `COMP-001` | Enforce positive buffer sizes and bounds-check every transfer and kernel. | ISO/IEC 14882:2024 |
| `COMP-002` | Support dense, batched, and `MoE` quantized matrix operations. | `GGUF` v3 |
| `COMP-003` | Provide attention, DeltaNet, `HC`, `MoE`, `QSA`, and sampling ops. | Qwen3.5, Qwen4 |
| `COMP-004` | Use hosted C++23 plus sibling `gguf` with zero back-dependencies. | ISO/IEC 14882:2024 |
| `COMP-005` | Separate `generic` kernels from `x86_64` and `amd/zen3` overrides. | `AMD` Zen 3 `ISA` |

## Formal Verification Invariants

- `NoDispatchAfterFreeInv`: Freed buffer handles reject all operations.
- `ClosedRequiresNoLiveBufferInv`: Closed backends hold zero live buffers.

## Isolation Boundary

- Allowed dependencies: Sibling library `gguf` (`userspace/libs/gguf`).
- Forbidden imports: `victorios/`, `herald/`, `kernel/`, and `boot/` headers.
- Enforced automatically by `vanguard.py dag` and `sysml_verify`.

## Related Documents

- Overview: [README.md](README.md)
- Engineering Rules: [AGENTS.md](AGENTS.md)
- Root Architecture: [../../../ARCHITECTURE.md](../../../ARCHITECTURE.md)
