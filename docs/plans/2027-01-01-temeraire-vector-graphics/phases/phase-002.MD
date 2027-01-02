# Phase 002: Two-Dimensional Vector Path, Brush, Clip, and Glyph Lettering Engine

[Back to Plan Index](../PLAN.md) | Previous: [Phase 001](./phase-001.MD) | Next: [Phase 003](./phase-003.MD)

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `002` |
| Title | Two-Dimensional Vector Path, Brush, Clip, and Glyph Lettering Engine |
| Covered Regions | `R2` |
| Prerequisite Phases | `001` |
| Assigned Requirement Deltas | `TEM-003` (`-01..-04`), `TEM-004` (`-01..-04`) |
| Status | `COMPLETED` |

## Objective

Implement the complete two-dimensional vector geometry, glyph lettering, command-recording, brush, analytic winding rasteriser, and dirty-tile compositor pipeline. Support both anti-aliased `Dreadnought` chrome rendering within `16.6 ms` (`1920x1080`) and planar triangle-mesh glyph extrusion for `Orion` scene signage.

## Entry Criteria

- Phase `001` exit criteria verified and green (`Math.hpp`, `Bounds.hpp`, `Colour.hpp`, `MultiRegionSurface.hpp`, and `DamageTracker.hpp` available).
- Five shared Vanguard gates and library-only `temeraire` proof audit pass.

## Regions and Requirement Deltas

### Added Requirements (`ADD`)

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :---: | :--- | :--- | :--- |
| `TEM-003` | — | `R2` | The vector geometry engine shall construct bounded contour paths, expanded strokes, and outline glyph runs without unbounded recursion. | Parent (`4` leaves) | `Z3`, `ESBMC`, `GTest` |
| `TEM-003-01` | `TEM-003` | `R2` | The path builder shall flatten quadratic and cubic curve segments within a static ceiling of 64 segments per curve. | `userspace/libs/temeraire/include/temeraire/Path2D.hpp` (`new`) | `unit`, `fuzz`, `coverage`, `Z3`, `ESBMC` |
| `TEM-003-02` | `TEM-003` | `R2` | The stroke expander shall generate closed outlines for butt, square, and round caps with mitre-limit bevel fallback. | `userspace/libs/temeraire/src/Stroke2D.cpp` (`new`) | `unit`, `fuzz`, `resilience`, `coverage`, `Z3`, `ESBMC` |
| `TEM-003-03` | `TEM-003` | `R2` | The glyph shaper shall build multi-contour character outlines from validated finite control points and lay out positioned text runs. | `userspace/libs/temeraire/include/temeraire/Glyph2D.hpp` (`new`) | `unit`, `fuzz`, `resilience`, `usability`, `accessibility`, `coverage`, `ESBMC` |
| `TEM-003-04` | `TEM-003` | `R2` | The glyph triangulator shall tessellate closed vector glyph contours into planar triangle meshes for three-dimensional scene signage. | `userspace/libs/temeraire/src/GlyphTriangulator.cpp` (`new`) | `unit`, `integration`, `fuzz`, `coverage`, `Z3`, `ESBMC` |
| `TEM-004` | — | `R2` | The vector rasteriser shall shade clipped anti-aliased paths across dirty 64x64 tiles within a 16.6 ms frame budget. | Parent (`4` leaves) | `Z3`, `TLA+`, `ESBMC`, `GTest` |
| `TEM-004-01` | `TEM-004` | `R2` | The vector command list shall record immutable draw batches with a bounded 32-level affine transform and scissor stack. | `userspace/libs/temeraire/include/temeraire/CommandList2D.hpp` (`new`) | `unit`, `resilience`, `fuzz`, `coverage`, `TLA+`, `ESBMC` |
| `TEM-004-02` | `TEM-004` | `R2` | The brush evaluator shall sample solid colours, multi-stop linear gradients, and radial gradients in premultiplied linear light. | `userspace/libs/temeraire/include/temeraire/Brush2D.hpp` (`new`) | `unit`, `fuzz`, `coverage`, `Z3`, `ESBMC` |
| `TEM-004-03` | `TEM-004` | `R2` | The winding rasteriser shall compute analytic pixel coverage under non-zero and even-odd fill rules across binned 16x16 tiles. | `userspace/libs/temeraire/src/WindingRaster2D.cpp` (`new`) | `unit`, `fuzz`, `coverage`, `Z3`, `ESBMC` |
| `TEM-004-04` | `TEM-004` | `R2` | The vector tile compositor shall skip untouched 64x64 tiles and finish a 1920x1080 frame within 16.6 ms. | `userspace/libs/temeraire/src/TileCompositor2D.cpp` (`new`) | `unit`, `integration`, `performance`, `coverage`, `TLA+` |

### Modified Requirements (`MODIFY`)

None.

### Deprecated Requirements (`DEPRECATE`)

None.

## Model-First `SysML` v2 and `TCB` Deltas

Apply these model updates before creating `R2` source files:

- `userspace/libs/temeraire/models/sysml/temeraire_requirements.sysml`: Add `TEM-003` (`-01..-04`) and `TEM-004` (`-01..-04`) with direct `doc /* ... */` text and `@NormativeRef`.
- `userspace/libs/temeraire/models/sysml/temeraire_architecture.sysml`: Add `Vector2DEnginePart` wired to `TemeraireLibrary` depending only on `FoundationAndTargetPart`.
- `userspace/libs/temeraire/models/sysml/temeraire_verification.sysml`: Add `@VerificationTrace` definitions binding every `R2` leaf to its single file, proofs, and tests.
- `verification/tcb_assumptions.md`: No change (`0 B` Ring-0 `TCB` impact; `strict_tcb_paths` preserved).

## Implementation Work Packages

Keep every function within `<= 50` body lines, `<= 5` parameters, `<= 4` nesting levels, and `<= 12` cyclomatic complexity. Keep every file within `<= 800` lines and every leaf within `<= 10` symbols.

| Work Package | Action / Requirement ID | Target File (`new`/`modified`) | Planned Symbols (`<= 10` total) | `@satisfies` Updates |
| :--- | :--- | :--- | :--- | :--- |
| `WP-002-01` | `ADD TEM-003-01` | `userspace/libs/temeraire/include/temeraire/Path2D.hpp` (`new`) | `kMaxCurveSegments`, `PathVerb`, `PathSegment`, `Path2D`, `flattenQuadratic`, `flattenCubic`, `appendRoundedRect` | Add `@satisfies TEM-003-01` to every top-level symbol. |
| `WP-002-02` | `ADD TEM-003-02` | `userspace/libs/temeraire/src/Stroke2D.cpp` (`new`) | `LineCap`, `LineJoin`, `StrokeStyle`, `expandStrokePath`, `emitCapOutline`, `emitJoinOutline` | Add `@satisfies TEM-003-02` to every top-level symbol. |
| `WP-002-03` | `ADD TEM-003-03` | `userspace/libs/temeraire/include/temeraire/Glyph2D.hpp` (`new`) | `GlyphControlPoint`, `GlyphContour`, `GlyphOutline`, `PositionedGlyph`, `validateGlyphControlPoints`, `layoutTextRun` | Add `@satisfies TEM-003-03` to every top-level symbol. |
| `WP-002-04` | `ADD TEM-003-04` | `userspace/libs/temeraire/src/GlyphTriangulator.cpp` (`new`) | `PlanarTriangle`, `triangulateGlyphContours`, `computeContourWinding`, `earClipContour` | Add `@satisfies TEM-003-04` to every top-level symbol. |
| `WP-002-05` | `ADD TEM-004-01` | `userspace/libs/temeraire/include/temeraire/CommandList2D.hpp` (`new`) | `kMaxStateStackDepth`, `Affine2D`, `ScissorRect`, `DrawCommand2D`, `CommandList2D`, `pushState`, `popState` | Add `@satisfies TEM-004-01` to every top-level symbol. |
| `WP-002-06` | `ADD TEM-004-02` | `userspace/libs/temeraire/include/temeraire/Brush2D.hpp` (`new`) | `kMaxGradientStops`, `BrushKind`, `GradientStop`, `Brush2D`, `sampleSolidBrush`, `sampleLinearGradient`, `sampleRadialGradient` | Add `@satisfies TEM-004-02` to every top-level symbol. |
| `WP-002-07` | `ADD TEM-004-03` | `userspace/libs/temeraire/src/WindingRaster2D.cpp` (`new`) | `FillRule`, `TileEdge`, `accumulateSignedArea`, `coverageFromWinding`, `rasteriseTile16x16` | Add `@satisfies TEM-004-03` to every top-level symbol. |
| `WP-002-08` | `ADD TEM-004-04` | `userspace/libs/temeraire/src/TileCompositor2D.cpp` (`new`) | `TileCompositor2D`, `binCommandsToTiles`, `compositeDirtyTile64`, `renderCommandList2D` | Add `@satisfies TEM-004-04` to every top-level symbol. |

## Verification, Formal Proof, and Regression Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | `temeraire_tests` (`Vector2DTest.cpp`) | `TEM-003-01..04`, `TEM-004-01..04` | Non-zero executed tests, zero failures. |
| `integration` | Glyph-to-triangle-mesh and dirty-tile compositor tests | `TEM-003-04`, `TEM-004-04` | Clean tiles retain byte-exact prior pixels; glyph meshes form valid closed triangles. |
| `resilience` | Stack overflow/underflow, acute mitre spike, and non-finite control-point tests | `TEM-003-02`, `TEM-003-03`, `TEM-004-01` | Invalid commands fail closed without mutating state. |
| `fuzz` | `userspace/libs/temeraire/verification/fuzz/fuzz_vector2d.cpp` (`5000+` runs) | `TEM-003-01..04`, `TEM-004-01..03` | Zero `ASan`, `UBSan`, or unsigned-overflow faults. |
| `performance` | `1920x1080` two-dimensional UI frame benchmark | `TEM-004-04` | Completes within `16.6 ms` (`60 Hz`) and skips untouched `64x64` tiles. |
| `usability` / `accessibility` | Crisp multi-size glyph legibility and high-contrast stroke checks | `TEM-003-03` | Clear contrast and zero clipped stems across tested point sizes. |
| `coverage` | `gcov` on `R2` files | All Phase `002` leaves | `>= 90%` lines, `>= 95%` functions, `>= 70%` branches. |
| Formal Proof (`Z3`) | `userspace/libs/temeraire/verification/smt/vector2d_proof.py` | `TEM-003-01..02`, `TEM-003-04`, `TEM-004-02..03` | Soundness `unsat`, valid model `sat`, relaxed-guard mutant `sat`. |
| Formal Proof (`TLA+`) | `userspace/libs/temeraire/verification/tla/CommandStack2D.tla` | `TEM-004-01`, `TEM-004-04` | Stack depth invariant `[0, 32]` and dirty-tile skip safety hold. |
| Formal Proof (`ESBMC`) | `userspace/libs/temeraire/verification/bmc/vector2d_bmc.cpp` | `TEM-003-01..04`, `TEM-004-01..03` | Passes with `--unwind` bounds and failing vacuity probe macro. |
| Regression | Re-run Phase `001` tests inside `temeraire_tests` | `TEM-001..TEM-002` | Zero regressions in `R1`. |
| Shared Vanguard Gates & Audit | Five shared `CTest` Vanguard gates + library-only Python audit for `temeraire` | `TEM-001..TEM-004` | Exit code `0`, zero orphan code. |

- **Phase Waivers (`11`-Discipline Matrix):** `smoke` and `security` receive phase waivers in Phase `002` because the top-level consumer facade and final library build audit close in Phase `006`.

## Risks, Mitigations, and Rollback Strategy

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| Collinear or self-intersecting glyph contours stall ear-clipping | Medium | Bound ear-clip iterations statically and reject degenerate contours cleanly with explicit error status. |
| Analytic winding overflows on nearly horizontal sub-pixel segments | Low | Guard inverse slope division against tiny `dy` values and verify coverage bounds `[0, 1]` in `Z3`. |
| `1920x1080` CPU tile compositor exceeds `16.6 ms` under complex scenes | Medium | Skip clean `64x64` tiles via `DamageTracker` and pre-bin edges into `16x16` micro-tiles; Phase `005` adds `SIMD` workers. |

- **Rollback Strategy:** Revert Phase `002` commit and remove `Vector2DEnginePart` from `temeraire_architecture.sysml`; `R1` stays intact.

## Exit Criteria Checklist

- [x] `R2` `SysML` v2 model updates validated first.
- [x] All eight `R2` files pass formatting, Doxygen `AST`, `ASD-STE100`, `MISRA-M23-022`, and symbol limits.
- [x] `temeraire_tests` passes `R1` and `R2` with `1920x1080` budget `<= 16.6 ms`.
- [x] `vector2d_proof.py`, `CommandStack2D.tla`, and `vector2d_bmc.cpp` pass with mutant and vacuity checks.
- [x] Five shared Vanguard gates and library-only proof audit exit `0`.
