# Phase 005: Pluggable CPU `SIMD` and Portable Accelerator Tile Execution Backends

[Back to Plan Index](../PLAN.md) | Previous: [Phase 004](./phase-004.MD) | Next: [Phase 006](./phase-006.MD)

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `005` |
| Title | Pluggable CPU `SIMD` and Portable Accelerator Tile Execution Backends |
| Covered Regions | `R5` |
| Prerequisite Phases | `002`, `004` |
| Assigned Requirement Deltas | `TEM-009` (`-01..-04`) |
| Status | `COMPLETED` |

## Objective

Unify two-dimensional (`R2`) and three-dimensional (`R3`/`R4`) tile workloads behind one lock-free, disjoint-tile execution contract. Provide a deterministic `4`-wide `SIMD` CPU baseline with an identical scalar fallback, plus an optional runtime-loaded `OpenCL` 1.2 `C99` accelerator backend via sibling `userspace/libs/compute` and `userspace/libs/opencl` (`Ellesmere` `MEC` / `GK107GL` `QMD` compatible) with full `RAII` cleanup and verified CPU-oracle parity.

## Entry Criteria

- Phases `002` and `004` exit criteria verified and green.
- Five shared Vanguard gates and library-only proof audit pass.

## Regions and Requirement Deltas

### Added Requirements (`ADD`)

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :---: | :--- | :--- | :--- |
| `TEM-009` | — | `R5` | The execution backend shall dispatch tile workloads across deterministic SIMD workers or portable GPU queues with automatic fallback and RAII cleanup. | Parent (`4` leaves) | `Z3`, `TLA+`, `ESBMC`, `GTest` |
| `TEM-009-01` | `TEM-009` | `R5` | The tile scheduler shall partition dirty 64x64 tiles across at most 16 worker queues without shared-tile write races. | `userspace/libs/temeraire/include/temeraire/TileExecutor.hpp` (`new`) | `unit`, `integration`, `performance`, `coverage`, `Z3`, `TLA+`, `ESBMC` |
| `TEM-009-02` | `TEM-009` | `R5` | The SIMD tile backend shall execute 4-wide packed pixel shading on x86_64 hosts with an identical scalar fallback. | `userspace/libs/temeraire/src/CpuTileBackend.cpp` (`new`) | `unit`, `performance`, `coverage`, `Z3`, `ESBMC` |
| `TEM-009-03` | `TEM-009` | `R5` | The accelerator tile backend shall fall back cleanly to SIMD execution on device failure and release every handle on teardown. | `userspace/libs/temeraire/src/OpenClTileBackend.cpp` (`new`) | `unit`, `integration`, `resilience`, `coverage`, `TLA+`, `ESBMC` |
| `TEM-009-04` | `TEM-009` | `R5` | Portable C99 accelerator tile kernels shall match reference colour outputs within one 8-bit step and preserve exact picking identifiers. | `userspace/libs/temeraire/kernels/generic/TemeraireTiles.cl` (`new`) | `unit`, `integration`, `fuzz`, `coverage`, `Z3` |

### Modified Requirements (`MODIFY`)

None.

### Deprecated Requirements (`DEPRECATE`)

None.

## Model-First `SysML` v2 and `TCB` Deltas

Apply these model updates before creating `R5` source files:

- `userspace/libs/temeraire/models/sysml/temeraire_requirements.sysml`: Add `TEM-009` (`-01..-04`) with direct `doc /* ... */` text and `@NormativeRef`.
- `userspace/libs/temeraire/models/sysml/temeraire_architecture.sysml`: Add `ExecutionBackendPart` wired to `TemeraireLibrary` depending on `Vector2DEnginePart` and `ShadingAndLightingPart`.
- `userspace/libs/temeraire/models/sysml/temeraire_verification.sysml`: Add `@VerificationTrace` definitions binding every `R5` leaf to its single file, proofs, and tests.
- `verification/tcb_assumptions.md`: No change (`0 B` Ring-0 `TCB` impact; `strict_tcb_paths` preserved).

## Implementation Work Packages

Keep every function within `<= 50` body lines, `<= 5` parameters, `<= 4` nesting levels, and `<= 12` cyclomatic complexity. Keep every file within `<= 800` lines and every leaf within `<= 10` symbols.

| Work Package | Action / Requirement ID | Target File (`new`/`modified`) | Planned Symbols (`<= 10` total) | `@satisfies` Updates |
| :--- | :--- | :--- | :--- | :--- |
| `WP-005-01` | `ADD TEM-009-01` | `userspace/libs/temeraire/include/temeraire/TileExecutor.hpp` (`new`) | `kMaxWorkerQueues`, `BackendKind`, `TileJob`, `TileBackend`, `TileExecutor`, `partitionDirtyTiles`, `dispatchTiles` | Add `@satisfies TEM-009-01` to every top-level symbol. |
| `WP-005-02` | `ADD TEM-009-02` | `userspace/libs/temeraire/src/CpuTileBackend.cpp` (`new`) | `CpuTileBackend`, `shadeSpanScalar`, `shadeSpanSimd4`, `executeTile2D`, `executeTile3D` | Add `@satisfies TEM-009-02` to every top-level symbol. |
| `WP-005-03` | `ADD TEM-009-03` | `userspace/libs/temeraire/src/OpenClTileBackend.cpp` (`new`) | `OpenClBackendState`, `OpenClTileBackend`, `tryInitialiseAccelerator`, `releaseAcceleratorHandles`, `executeWithFallback` | Add `@satisfies TEM-009-03` to every top-level symbol. |
| `WP-005-04` | `ADD TEM-009-04` | `userspace/libs/temeraire/kernels/generic/TemeraireTiles.cl` (`new`) | `temeraire_shade_tile2d`, `temeraire_raster_tile3d`, `temeraire_resolve_pick`, `temeraire_encode_srgb` | Add `@satisfies TEM-009-04` to every top-level kernel. |

## Verification, Formal Proof, and Regression Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | `temeraire_tests` (`TileBackendTest.cpp`) | `TEM-009-01..04` | Non-zero executed tests, zero failures. |
| `integration` | Multi-worker tile partition and offline/mocked `OpenCL` parity tests | `TEM-009-01`, `TEM-009-03`, `TEM-009-04` | Zero write races; colour delta `<= 1` `8`-bit step; exact picking ID parity. |
| `resilience` | Forced `libOpenCL.so` missing, compile error, and `VRAM` exhaustion fallback tests | `TEM-009-03` | Clean fallback to `CpuTileBackend` with zero leaked handles. |
| `fuzz` | `userspace/libs/temeraire/verification/fuzz/fuzz_backend.cpp` (`5000+` runs) | `TEM-009-04` | Zero `ASan`, `UBSan`, or unsigned-overflow faults on tile payloads. |
| `performance` | `1920x1080` full-frame and `3840x2160` (`<= 25%` dirty tiles) `SIMD` benchmark | `TEM-009-01`, `TEM-009-02` | Meets `<= 16.6 ms` (`60 Hz`) frame budget within `<= 64 MB` `RSS`. |
| `coverage` | `gcov` on `R5` C++ files | `TEM-009-01..03` | `>= 90%` lines, `>= 95%` functions, `>= 70%` branches. |
| Formal Proof (`Z3`) | `userspace/libs/temeraire/verification/smt/tile_backend_proof.py` | `TEM-009-01..02`, `TEM-009-04` | Disjoint tile ownership, scalar/`SIMD` parity, and `1/255` bound verified (`unsat`/`sat`/mutant `sat`). |
| Formal Proof (`TLA+`) | `userspace/libs/temeraire/verification/tla/TileBackendLifecycle.tla` | `TEM-009-01`, `TEM-009-03` | No dual-writer tile race; teardown releases every handle on every path. |
| Formal Proof (`ESBMC`) | `userspace/libs/temeraire/verification/bmc/tile_backend_bmc.cpp` | `TEM-009-01..03` | Passes with `--unwind` bounds and failing vacuity probe macro. |
| Regression | Re-run Phase `001`..`004` tests inside `temeraire_tests` | `TEM-001..TEM-008` | Zero regressions. |
| Shared Vanguard Gates & Audit | Five shared `CTest` Vanguard gates + library-only Python audit for `temeraire` | `TEM-001..TEM-009` | Exit code `0`, zero orphan code. |

- **Phase Waivers (`11`-Discipline Matrix):** `smoke`, `security`, `usability`, and `accessibility` receive phase waivers in Phase `005` pending Phase `006` facade, diagnostics, and full release verification.

## Risks, Mitigations, and Rollback Strategy

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| Link-time `OpenCL` `SDK` leaks into `temeraire` builds | High | Reuse `opencl::Loader` `dlopen` exclusively with zero link-time vendor libraries. |
| Non-`x86_64` or older CPUs lack `SSE2` / `4`-wide `SIMD` | Low | Provide identical scalar fallback compiled unconditionally and cross-checked in `TileBackendTest.cpp`. |
| Overlapping dirty tile index ranges cause data races across worker threads | High | Partition strictly disjoint tile indices and prove exclusivity in `Z3` and `TLA+`. |

- **Rollback Strategy:** Revert Phase `005` commit and keep CPU-only direct calls into `R2`/`R3`/`R4`.

## Exit Criteria Checklist

- [x] `R5` `SysML` v2 model updates validated first.
- [x] All four `R5` files (including `TemeraireTiles.cl`) pass formatting, Doxygen `AST`, `ASD-STE100`, `MISRA-M23-022`, and symbol limits.
- [x] `temeraire_tests` passes `R1`..`R5` including `<= 16.6 ms` `SIMD` benchmark and fallback fault-injection tests.
- [x] `tile_backend_proof.py` (`Z3`), `TileBackendLifecycle.tla` (`TLA+`), and `tile_backend_bmc.cpp` (`ESBMC`) pass with mutant and vacuity checks.
- [x] Five shared Vanguard gates and library-only proof audit exit `0`.
