# Phase 006: Consumer Facades, Accessible Diagnostics, Build Wiring, and Vanguard Release Assurance

[Back to Plan Index](../PLAN.md) | Previous: [Phase 005](./phase-005.MD) | Next: None

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `006` |
| Title | Consumer Facades, Accessible Diagnostics, Build Wiring, and Vanguard Release Assurance |
| Covered Regions | `R6` |
| Prerequisite Phases | `005` |
| Assigned Requirement Deltas | `TEM-010` (`-01..-04`) |
| Status | `COMPLETED` |

## Objective

Expose the production `DreadnoughtBridge` atomic multi-region commit adapter and the header-clean `OrionFacade` offscreen renderer mirroring `Orion`'s `graphics::Renderer`. Add plain-text operator diagnostics with high-contrast zero-motion wireframe inspection, finalise `CMakeLists.txt` and `vanguard.toml` integration, and close all `11` Vanguard testing disciplines with **zero waivers**.

## Entry Criteria

- Phase `005` exit criteria verified and green (`R1`..`R5` complete and verified).
- Five shared Vanguard gates and library-only proof audit pass.

## Regions and Requirement Deltas

### Added Requirements (`ADD`)

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :---: | :--- | :--- | :--- |
| `TEM-010` | — | `R6` | The integration subsystem shall expose zero-copy display-compositor and simulation-engine facades with accessible diagnostics and zero core-system back-dependencies. | Parent (`4` leaves) | `TLA+`, `ESBMC`, `GTest` |
| `TEM-010-01` | `TEM-010` | `R6` | The display-compositor bridge shall package segmented surface descriptors, colour-space tags, and coalesced 64x64 damage rectangles into one atomic frame commit. | `userspace/libs/temeraire/include/temeraire/DreadnoughtBridge.hpp` (`new`) | `unit`, `integration`, `system`, `performance`, `coverage`, `TLA+`, `ESBMC` |
| `TEM-010-02` | `TEM-010` | `R6` | The simulation-renderer facade shall implement offscreen multisample rendering, entity picking, pixel readback, and linear surface scaling without external graphics headers. | `userspace/libs/temeraire/include/temeraire/OrionFacade.hpp` (`new`) | `unit`, `smoke`, `integration`, `system`, `coverage`, `ESBMC` |
| `TEM-010-03` | `TEM-010` | `R6` | The diagnostics reporter shall emit plain-text backend, tile-damage, and frame-time summaries while supporting high-contrast zero-motion wireframe inspection. | `userspace/libs/temeraire/include/temeraire/Diagnostics.hpp` (`new`) | `unit`, `usability`, `accessibility`, `coverage`, `ESBMC` |
| `TEM-010-04` | `TEM-010` | `R6` | The library build shall compile under strict C++23 warnings within 64 MB test memory and pass sanitiser, fuzzer, and proof gates. | `userspace/libs/temeraire/CMakeLists.txt` (`new`) | `unit`, `smoke`, `security`, `fuzz`, `performance`, `coverage` |

### Modified Requirements (`MODIFY`)

None.

### Deprecated Requirements (`DEPRECATE`)

None.

## Model-First `SysML` v2 and `TCB` Deltas

Apply these model updates before creating `R6` source files:

- `userspace/libs/temeraire/models/sysml/temeraire_requirements.sysml`: Add `TEM-010` (`-01..-04`) with direct `doc /* ... */` text and `@NormativeRef`.
- `userspace/libs/temeraire/models/sysml/temeraire_architecture.sysml`: Add `ConsumerFacadePart` wired to `TemeraireLibrary` depending on `ExecutionBackendPart`.
- `userspace/libs/temeraire/models/sysml/temeraire_verification.sysml`: Add `@VerificationTrace` definitions binding every `R6` leaf to its single file, proofs, and tests.
- `models/sysml/architecture/system.sysml`: Confirm `ExternalUserspaceLibraries` exposes `temeraire` cleanly with zero back-dependencies.
- `vanguard.toml`: Register `temeraire_asan_tests` and `temeraire` fuzz targets under `[[sanitisers.test_suites]]` and `[[sanitisers.fuzz_targets]]`, and add `temeraire` to `code_standards` `architecture_modules`.
- `verification/tcb_assumptions.md`: No change (`0 B` Ring-0 `TCB` impact; `strict_tcb_paths` preserved).

## Implementation Work Packages

Keep every function within `<= 50` body lines, `<= 5` parameters, `<= 4` nesting levels, and `<= 12` cyclomatic complexity. Keep every file within `<= 800` lines and every leaf within `<= 10` symbols.

| Work Package | Action / Requirement ID | Target File (`new`/`modified`) | Planned Symbols (`<= 10` total) | `@satisfies` Updates |
| :--- | :--- | :--- | :--- | :--- |
| `WP-006-01` | `ADD TEM-010-01` | `userspace/libs/temeraire/include/temeraire/DreadnoughtBridge.hpp` (`new`) | `ColourSpaceTag`, `FrameCommit2D`, `buildAtomicCommit`, `validateCommitBounds` | Add `@satisfies TEM-010-01` to every top-level symbol. |
| `WP-006-02` | `ADD TEM-010-02` | `userspace/libs/temeraire/include/temeraire/OrionFacade.hpp` (`new`) | `SceneFrame3D`, `RendererFacade`, `setSamples`, `samples`, `maxSamples`, `render`, `pick`, `pixel`, `present`, `translucentDraws` | Add `@satisfies TEM-010-02` to every top-level symbol. |
| `WP-006-03` | `ADD TEM-010-03` | `userspace/libs/temeraire/include/temeraire/Diagnostics.hpp` (`new`) | `InspectionMode`, `FrameDiagnostics`, `formatDiagnosticsText`, `renderHighContrastWireframe` | Add `@satisfies TEM-010-03` to every top-level symbol. |
| `WP-006-04` | `ADD TEM-010-04` | `userspace/libs/temeraire/CMakeLists.txt` (`new`) | `temeraire`, `temeraire_tests`, `Temeraire::Core` | Register strict `-Wall -Wextra -Wpedantic -Werror` flags and `VICTORIOS_LIBS_BUILD_TESTS` gate. |

## Verification, Formal Proof, and Regression Plan

Zero waivers remain across all `11` Vanguard testing disciplines at Phase `006` release closure:

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | `temeraire_tests` (full `R1`..`R6` suite) | `TEM-001..TEM-010` | Non-zero executed tests, zero failures. |
| `smoke` | Standalone `OrionFacade` offscreen render + `pixel()`/`pick()` health check | `TEM-010-02`, `TEM-010-04` | Renders cleanly in headless mode with zero external graphics libraries. |
| `integration` | `DreadnoughtBridge` atomic commit + `OrionFacade` `640x360` capture contract | `TEM-010-01`, `TEM-010-02` | Valid `<= 16` segment descriptors and `<= 32` damage rects; exact picking parity. |
| `system` | End-to-end 2D chrome + 3D `Orion` scene + vector glyph placard workflow | `TEM-010-01`, `TEM-010-02` | Complete frame renders, picks, blits, and packages commit cleanly. |
| `coverage` | `gcov` across entire `userspace/libs/temeraire/` library | `TEM-001..TEM-010` | `>= 90%` lines, `>= 95%` functions, `>= 70%` branches (`>= 80%` / `>= 60%` per file). |
| `fuzz` | `fuzz_foundation`, `fuzz_vector2d`, `fuzz_raster3d`, `fuzz_shading`, `fuzz_backend` | `TEM-001..TEM-010` | `5000+` runs each under `ASan`/`UBSan`/unsigned-overflow, zero crashes. |
| `performance` | `1920x1080` and dirty `3840x2160` frame budget + peak `RSS` gate | `TEM-004-04`, `TEM-009-02`, `TEM-010-01`, `TEM-010-04` | `<= 16.6 ms` frame budget and `<= 64 MB` host test `RSS`. |
| `security` | Static security scan + zero-third-party/zero-back-dependency `DAG` check | `TEM-010-04` | Zero unsafe findings; `temeraire_asan_tests` green. |
| `resilience` | Combined invalid-input, fallback, and out-of-bounds fault-injection suite | `TEM-001..TEM-010` | All fault paths fail closed with zero leaks. |
| `usability` | Plain-text `Diagnostics` summary output audit | `TEM-010-03` | Clear active metrics (`backend`, `dirtyTiles`, `frameMs`). |
| `accessibility` | High-contrast zero-motion wireframe mode verification | `TEM-010-03` | Crisp contrast ratio and zero animated transitions. |
| Formal Proof (`TLA+`) | `userspace/libs/temeraire/verification/tla/AtomicFrameCommit.tla` | `TEM-010-01` | Atomic commit invariant holds across segment and damage updates. |
| Formal Proof (`ESBMC`) | `userspace/libs/temeraire/verification/bmc/facade_bmc.cpp` | `TEM-010-01..03` | Passes with `--unwind` bounds and failing vacuity probe macro. |
| Shared Vanguard Gates & Audit | Five shared `CTest` Vanguard gates + library-only Python audit for `temeraire` | `TEM-001..TEM-010` | Exit code `0`, zero orphan code, every local proof verified. |

- **11-Discipline Waiver Count:** `0` waivers (all `11` disciplines executed and verified).

## Risks, Mitigations, and Rollback Strategy

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| Facade headers accidentally pull `OpenGL`, `SDL2`, or `GLM` transitively | High | Compile an isolated header-only smoke test with zero third-party include directories. |
| Host test `RSS` crosses `64 MB` when combining `3840x2160` and `MSAA` tests | Medium | Reuse target storage across tests and assert peak `RSS <= 64 MB` in `CMakeLists.txt` / performance tests. |
| Missing `Doxygen` `AST` or `MISRA` annotations block `vanguard.toml` gates | Low | Run all five shared Vanguard gates on every commit inside the phase. |

- **Rollback Strategy:** Revert Phase `006` commit to restore prior library-only state without affecting core OS builds.

## Exit Criteria Checklist

- [x] `R6` `SysML` v2 models, `system.sysml`, and `vanguard.toml` updated first and validated.
- [x] All four `R6` files pass formatting, Doxygen `AST`, `ASD-STE100`, `MISRA-M23-022`, and symbol limits.
- [x] `temeraire_tests` passes `100%` across `R1`..`R6` within `<= 64 MB` `RSS`.
- [x] Zero waivers remain across all `11` Vanguard testing disciplines.
- [x] `AtomicFrameCommit.tla` (`TLA+`) and `facade_bmc.cpp` (`ESBMC`) pass with vacuity checks.
- [x] Five shared Vanguard gates and library-only proof audit exit `0`.
- [x] Release commit engineering report saved under `docs/reports/commits/`.
