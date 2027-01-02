# Phase 003: Three-Dimensional Mesh Pipeline, Tile Rasteriser, Multisampling, Picking, and Translucency

[Back to Plan Index](../PLAN.md) | Previous: [Phase 002](./phase-002.MD) | Next: [Phase 004](./phase-004.MD)

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `003` |
| Title | Three-Dimensional Mesh Pipeline, Tile Rasteriser, Multisampling, Picking, and Translucency |
| Covered Regions | `R3` |
| Prerequisite Phases | `001` |
| Assigned Requirement Deltas | `TEM-005` (`-01..-04`), `TEM-006` (`-01..-04`) |
| Status | `COMPLETED` |

## Objective

Build the deterministic three-dimensional geometry, tile-binning, multisampled rasterisation, entity-picking, translucency, editor-overlay, and inspection-layer pipeline. Match `Orion` offscreen semantics exactly: reversed-Z depth, top-left edge rules, `1x`/`2x`/`4x`/`8x` `MSAA`, nearest-covered non-zero-opacity `32`-bit entity picking, bounded intersecting-triangle subdivision, and isolated through-scene inspection passes.

## Entry Criteria

- Phase `001` exit criteria verified and green (`Math.hpp`, `Bounds.hpp`, `RenderTarget.hpp`, and `DamageTracker.hpp` available).
- No dependency on Phase `002` is required because `R3` branches directly from `R1` in the acyclic `DAG`.

## Regions and Requirement Deltas

### Added Requirements (`ADD`)

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :---: | :--- | :--- | :--- |
| `TEM-005` | — | `R3` | The three-dimensional geometry pipeline shall validate shared triangle meshes, clip frustum boundaries, and rasterise multisampled depth-buffered tiles. | Parent (`4` leaves) | `Z3`, `ESBMC`, `GTest` |
| `TEM-005-01` | `TEM-005` | `R3` | The mesh container shall store immutable triangle vertex attributes and reject non-multiple-of-three vertex buffers or singular normal transforms. | `userspace/libs/temeraire/include/temeraire/Mesh3D.hpp` (`new`) | `unit`, `resilience`, `fuzz`, `coverage`, `ESBMC` |
| `TEM-005-02` | `TEM-005` | `R3` | The homogeneous clipper shall clip each triangle against the six view-frustum planes into at most eight output triangles. | `userspace/libs/temeraire/src/Clipper3D.cpp` (`new`) | `unit`, `fuzz`, `coverage`, `Z3`, `ESBMC` |
| `TEM-005-03` | `TEM-005` | `R3` | The tile binner shall assign visible screen-space triangles to 64x64 coarse tiles and 16x16 fine raster bins deterministically. | `userspace/libs/temeraire/src/TileBinner3D.cpp` (`new`) | `unit`, `performance`, `fuzz`, `coverage`, `Z3`, `ESBMC` |
| `TEM-005-04` | `TEM-005` | `R3` | The triangle rasteriser shall apply top-left edge rules, perspective-correct attribute interpolation, and reversed-depth multisample testing across 16x16 bins. | `userspace/libs/temeraire/src/Raster3D.cpp` (`new`) | `unit`, `fuzz`, `performance`, `coverage`, `Z3`, `ESBMC` |
| `TEM-006` | — | `R3` | The visibility subsystem shall resolve nearest-sample entity picking, render editor overlays, and order translucent or inspection geometry deterministically. | Parent (`4` leaves) | `Z3`, `ESBMC`, `GTest` |
| `TEM-006-01` | `TEM-006` | `R3` | The picking resolver shall return the nearest covered non-zero-opacity sample entity identifier or zero for background and out-of-range coordinates. | `userspace/libs/temeraire/include/temeraire/Picking3D.hpp` (`new`) | `unit`, `integration`, `fuzz`, `coverage`, `Z3`, `ESBMC` |
| `TEM-006-02` | `TEM-006` | `R3` | The translucency sorter shall split intersecting translucent triangles within a static split bound, sort back-to-front by centre depth, and count draws. | `userspace/libs/temeraire/src/Translucency3D.cpp` (`new`) | `unit`, `fuzz`, `resilience`, `coverage`, `Z3`, `ESBMC` |
| `TEM-006-03` | `TEM-006` | `R3` | The editor overlay pass shall draw the optional ground grid and selected-entity outline without writing entity picking identifiers. | `userspace/libs/temeraire/src/EditorOverlay3D.cpp` (`new`) | `unit`, `usability`, `accessibility`, `coverage`, `ESBMC` |
| `TEM-006-04` | `TEM-006` | `R3` | The inspection pass shall composite optional through-scene geometry using an isolated depth buffer without casting scene shadows. | `userspace/libs/temeraire/src/InspectionPass3D.cpp` (`new`) | `unit`, `integration`, `coverage`, `ESBMC` |

### Modified Requirements (`MODIFY`)

None.

### Deprecated Requirements (`DEPRECATE`)

None.

## Model-First `SysML` v2 and `TCB` Deltas

Apply these model updates before creating `R3` source files:

- `userspace/libs/temeraire/models/sysml/temeraire_requirements.sysml`: Add `TEM-005` (`-01..-04`) and `TEM-006` (`-01..-04`) with direct `doc /* ... */` text and `@NormativeRef`.
- `userspace/libs/temeraire/models/sysml/temeraire_architecture.sysml`: Add `Raster3DPipelinePart` wired to `TemeraireLibrary` depending only on `FoundationAndTargetPart`.
- `userspace/libs/temeraire/models/sysml/temeraire_verification.sysml`: Add `@VerificationTrace` definitions binding every `R3` leaf to its single file, proofs, and tests.
- `verification/tcb_assumptions.md`: No change (`0 B` Ring-0 `TCB` impact; `strict_tcb_paths` preserved).

## Implementation Work Packages

Keep every function within `<= 50` body lines, `<= 5` parameters, `<= 4` nesting levels, and `<= 12` cyclomatic complexity. Keep every file within `<= 800` lines and every leaf within `<= 10` symbols.

| Work Package | Action / Requirement ID | Target File (`new`/`modified`) | Planned Symbols (`<= 10` total) | `@satisfies` Updates |
| :--- | :--- | :--- | :--- | :--- |
| `WP-003-01` | `ADD TEM-005-01` | `userspace/libs/temeraire/include/temeraire/Mesh3D.hpp` (`new`) | `Vertex3D`, `DrawItem3D`, `Mesh3D`, `computeNormalMatrix`, `validateMeshBuffer` | Add `@satisfies TEM-005-01` to every top-level symbol. |
| `WP-003-02` | `ADD TEM-005-02` | `userspace/libs/temeraire/src/Clipper3D.cpp` (`new`) | `kMaxClippedTriangles`, `ClipVertex`, `ClipTriangleList`, `clipAgainstPlane`, `clipTriangleToFrustum` | Add `@satisfies TEM-005-02` to every top-level symbol. |
| `WP-003-03` | `ADD TEM-005-03` | `userspace/libs/temeraire/src/TileBinner3D.cpp` (`new`) | `kCoarseTileSize`, `kFineBinSize`, `ScreenTriangle`, `TileBinList`, `computeTileBounds`, `binTrianglesToTiles` | Add `@satisfies TEM-005-03` to every top-level symbol. |
| `WP-003-04` | `ADD TEM-005-04` | `userspace/libs/temeraire/src/Raster3D.cpp` (`new`) | `MsaaSampleOffset`, `sampleOffsetsForCount`, `isTopLeftEdge`, `interpolatePerspective`, `rasteriseBin16x16` | Add `@satisfies TEM-005-04` to every top-level symbol. |
| `WP-003-05` | `ADD TEM-006-01` | `userspace/libs/temeraire/include/temeraire/Picking3D.hpp` (`new`) | `SampleHit`, `resolveNearestPickId`, `pickEntityAtPixel`, `writePickSample` | Add `@satisfies TEM-006-01` to every top-level symbol. |
| `WP-003-06` | `ADD TEM-006-02` | `userspace/libs/temeraire/src/Translucency3D.cpp` (`new`) | `kMaxTranslucentSplits`, `TranslucentBatch`, `splitIntersectingTriangles`, `sortBackToFront`, `countTranslucentDraws` | Add `@satisfies TEM-006-02` to every top-level symbol. |
| `WP-003-07` | `ADD TEM-006-03` | `userspace/libs/temeraire/src/EditorOverlay3D.cpp` (`new`) | `OverlayConfig`, `renderGroundGrid`, `renderSelectionOutline` | Add `@satisfies TEM-006-03` to every top-level symbol. |
| `WP-003-08` | `ADD TEM-006-04` | `userspace/libs/temeraire/src/InspectionPass3D.cpp` (`new`) | `InspectionLayer`, `renderInspectionLayer` | Add `@satisfies TEM-006-04` to every top-level symbol. |

## Verification, Formal Proof, and Regression Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | `temeraire_tests` (`Raster3DTest.cpp`) | `TEM-005-01..04`, `TEM-006-01..04` | Non-zero executed tests, zero failures. |
| `integration` | `MSAA` picking edge test and isolated `InspectionLayer` composite test | `TEM-006-01`, `TEM-006-04` | Nearest covered non-zero-opacity sample wins; inspection never touches scene shadows or depth. |
| `resilience` | Non-multiple-of-three vertices, singular scale matrices, and pathological intersecting quads | `TEM-005-01`, `TEM-006-02` | Clean rejection or static split ceiling hit with zero leaks or crashes. |
| `fuzz` | `userspace/libs/temeraire/verification/fuzz/fuzz_raster3d.cpp` (`5000+` runs) | `TEM-005-01..04`, `TEM-006-01..02` | Zero `ASan`, `UBSan`, or unsigned-overflow faults. |
| `performance` | Coarse/fine binning and `16x16` bin rasterisation microbenchmark | `TEM-005-03`, `TEM-005-04` | Deterministic bin counts and bounded host `RSS <= 64 MB`. |
| `usability` / `accessibility` | High-contrast ground grid and selection outline verification | `TEM-006-03` | Clear visual separation with zero picking-ID pollution. |
| `coverage` | `gcov` on `R3` files | All Phase `003` leaves | `>= 90%` lines, `>= 95%` functions, `>= 70%` branches. |
| Formal Proof (`Z3`) | `userspace/libs/temeraire/verification/smt/raster3d_proof.py` | `TEM-005-02..04`, `TEM-006-01..02` | Soundness `unsat`, valid model `sat`, relaxed-guard mutant `sat`. |
| Formal Proof (`ESBMC`) | `userspace/libs/temeraire/verification/bmc/raster3d_bmc.cpp` | `TEM-005-01..04`, `TEM-006-01..04` | Passes with `--unwind` bounds and failing vacuity probe macro. |
| Regression | Re-run Phase `001` and Phase `002` tests inside `temeraire_tests` | `TEM-001..TEM-004` | Zero regressions. |
| Shared Vanguard Gates & Audit | Five shared `CTest` Vanguard gates + library-only Python audit for `temeraire` | `TEM-001..TEM-006` | Exit code `0`, zero orphan code. |

- **Phase Waivers (`11`-Discipline Matrix):** `smoke` and `security` receive phase waivers in Phase `003` pending Phase `006` consumer facade and release packaging.

## Risks, Mitigations, and Rollback Strategy

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| Near-plane triangle crossing produces more than `8` triangles on chained plane clips | High | Clip into fixed-capacity ring buffers with explicit upper-bound guard proved in `Z3` and `ESBMC`. |
| Zero-opacity fragments overwrite entity picking IDs at `MSAA` edges | High | Test `coverageBand` and `opacity > 0` before writing depth/ID sample records. |
| Intersecting translucent meshes trigger quadratic split blow-up | Medium | Enforce static `kMaxTranslucentSplits` ceiling with deterministic depth-sorted fallback. |

- **Rollback Strategy:** Revert Phase `003` commit and remove `Raster3DPipelinePart` from `temeraire_architecture.sysml`; `R1` and `R2` stay intact.

## Exit Criteria Checklist

- [x] `R3` `SysML` v2 model updates validated first.
- [x] All eight `R3` files pass formatting, Doxygen `AST`, `ASD-STE100`, `MISRA-M23-022`, and symbol limits.
- [x] `temeraire_tests` passes `R1`..`R3` with exact picking and top-left edge coverage.
- [x] `raster3d_proof.py` (`Z3`) and `raster3d_bmc.cpp` (`ESBMC`) pass with mutant and vacuity checks.
- [x] Five shared Vanguard gates and library-only proof audit exit `0`.
