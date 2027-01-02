# Phase 001: Foundation Mathematics, Linear Colour Pipeline, and Multi-Region Tile Targets

[Back to Plan Index](../PLAN.md) | Previous: None | Next: [Phase 002](./phase-002.MD)

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `001` |
| Title | Foundation Mathematics, Linear Colour Pipeline, and Multi-Region Tile Targets |
| Covered Regions | `R1` |
| Prerequisite Phases | None |
| Assigned Requirement Deltas | `TEM-001` (`-01..-04`), `TEM-002` (`-01..-04`) |
| Status | `COMPLETED` |

## Objective

Establish the `userspace/libs/temeraire/` library skeleton, local `SysML` v2 model files, additive repository wiring, and `R1` foundation modules. Deliver finite floating-point transforms, linear-light `8`-bit, `10`-bit, and half-float colour conversion, segmented `3840x2160` surface views, multisample render targets, `64x64` dirty-tile damage coalescing, and bilinear target blitting.

## Entry Criteria

- Baseline commit sits cleanly at `9515603f` (`tools/vanguard` `421a054`).
- `PLAN.md` capture status is `LOCKED` with zero `TEM-*` ID collisions across existing models.
- Zero core OS modifications are required to start library scaffolding.

## Regions and Requirement Deltas

### Added Requirements (`ADD`)

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :---: | :--- | :--- | :--- |
| `TEM-001` | — | `R1` | The foundation subsystem shall compute deterministic floating-point transforms and linear-light colour conversions without undefined behaviour. | Parent (`4` leaves) | `Z3`, `ESBMC`, `GTest` |
| `TEM-001-01` | `TEM-001` | `R1` | The mathematics module shall evaluate vector, matrix, and right-handed perspective transforms with finite floating-point checks. | `userspace/libs/temeraire/include/temeraire/Math.hpp` (`new`) | `unit`, `fuzz`, `coverage`, `Z3`, `ESBMC` |
| `TEM-001-02` | `TEM-001` | `R1` | The bounds module shall reject non-finite coordinates, degenerate camera axes, and non-positive viewport dimensions before rendering. | `userspace/libs/temeraire/include/temeraire/Bounds.hpp` (`new`) | `unit`, `resilience`, `fuzz`, `coverage`, `ESBMC` |
| `TEM-001-03` | `TEM-001` | `R1` | The colour codec shall convert 8-bit, 10-bit, and half-float pixels into linear light before alpha blending. | `userspace/libs/temeraire/include/temeraire/Colour.hpp` (`new`) | `unit`, `fuzz`, `coverage`, `Z3`, `ESBMC` |
| `TEM-001-04` | `TEM-001` | `R1` | The transfer table shall encode linear colour channels back into target pixel formats with monotonic clamping. | `userspace/libs/temeraire/src/ColourLut.cpp` (`new`) | `unit`, `performance`, `coverage`, `Z3` |
| `TEM-002` | — | `R1` | The target subsystem shall manage segmented pixel surfaces, multisample attachments, and 64x64 dirty-tile damage masks. | Parent (`4` leaves) | `Z3`, `TLA+`, `ESBMC`, `GTest` |
| `TEM-002-01` | `TEM-002` | `R1` | The surface view shall address frames up to 3840x2160 across at most 16 segments of 4194304 B each. | `userspace/libs/temeraire/include/temeraire/MultiRegionSurface.hpp` (`new`) | `unit`, `integration`, `resilience`, `coverage`, `Z3`, `ESBMC` |
| `TEM-002-02` | `TEM-002` | `R1` | The render target shall bind colour, 32-bit entity identity, and floating-point depth attachments for 1, 2, 4, or 8 samples. | `userspace/libs/temeraire/include/temeraire/RenderTarget.hpp` (`new`) | `unit`, `resilience`, `coverage`, `TLA+`, `ESBMC` |
| `TEM-002-03` | `TEM-002` | `R1` | The damage tracker shall coalesce modified 64x64 pixel tiles into at most 32 aligned damage rectangles per submission. | `userspace/libs/temeraire/include/temeraire/DamageTracker.hpp` (`new`) | `unit`, `performance`, `fuzz`, `coverage`, `Z3`, `ESBMC` |
| `TEM-002-04` | `TEM-002` | `R1` | The target presenter shall read single pixels and scale resolved colour attachments bilinearly into destination surfaces. | `userspace/libs/temeraire/src/TargetBlit.cpp` (`new`) | `unit`, `integration`, `performance`, `coverage`, `ESBMC` |

### Modified Requirements (`MODIFY`)

None.

### Deprecated Requirements (`DEPRECATE`)

None.

## Model-First `SysML` v2 and `TCB` Deltas

Apply these model updates before creating `Temeraire` source files:

- `userspace/libs/temeraire/models/sysml/temeraire_requirements.sysml`: Add `TEM-001` (`-01..-04`) and `TEM-002` (`-01..-04`) with direct `doc /* ... */` text and `@NormativeRef`.
- `userspace/libs/temeraire/models/sysml/temeraire_architecture.sysml`: Add `TemeraireBlocks` package containing `FoundationAndTargetPart` wired to top-level `TemeraireLibrary`.
- `userspace/libs/temeraire/models/sysml/temeraire_verification.sysml`: Add `@VerificationTrace` definitions binding every `R1` leaf to its single file, proofs, and `temeraire_tests`.
- `models/sysml/architecture/system.sysml`: Register `TemeraireBlocks` inside `ExternalUserspaceLibraries`. Keep the `17` core OS modules in `ModuleDagSpec` unchanged.
- `vanguard.toml`: Add `TEM` to `satisfies_id_regex`, register `userspace_libs_temeraire` in `doxygen.ast_profiles`, and add include and source paths in `code_standards`.
- `verification/tcb_assumptions.md`: No change (`0 B` Ring-0 `TCB` impact; `strict_tcb_paths` preserved).

## Implementation Work Packages

Respect Clean Code limits (`<= 50` body lines per function, `<= 5` parameters, `<= 4` nesting levels, `<= 12` cyclomatic complexity, `<= 800` lines per file). Use `namespace temeraire` matching `include/temeraire/` (`MISRA-M23-022`), zero host OS back-dependencies, and `<= 10` symbols per leaf.

| Work Package | Action / Requirement ID | Target File (`new`/`modified`) | Planned Symbols (`<= 10` total) | `@satisfies` Updates |
| :--- | :--- | :--- | :--- | :--- |
| `WP-001-01` | `ADD TEM-001-01` | `userspace/libs/temeraire/include/temeraire/Math.hpp` (`new`) | `kPiF`, `Vec2`, `Vec3`, `Vec4`, `Mat4`, `dotVec3`, `crossVec3`, `normaliseVec3`, `Transform3D` (`toMatrix`), `CameraView` (`viewMatrix`, `reversedZProjection`) | Add `@satisfies TEM-001-01` to every top-level symbol (`<= 10`). |
| `WP-001-02` | `ADD TEM-001-02` | `userspace/libs/temeraire/include/temeraire/Bounds.hpp` (`new`) | `Status`, `kMaxCanvasWidth`, `kMaxCanvasHeight`, `isFiniteVec3`, `isFiniteMat4`, `validateViewport`, `validateCameraAxes` | Add `@satisfies TEM-001-02` to every top-level symbol. |
| `WP-001-03` | `ADD TEM-001-03` | `userspace/libs/temeraire/include/temeraire/Colour.hpp` (`new`) | `PixelFormat`, `LinearRgba`, `Rgba8`, `Rgb10A2`, `decodePixelToLinear`, `encodeLinearToPixel`, `blendLinearOver`, `halfToFloat` | Add `@satisfies TEM-001-03` to every top-level symbol. |
| `WP-001-04` | `ADD TEM-001-04` | `userspace/libs/temeraire/src/ColourLut.cpp` (`new`) | `buildSrgbDecodeLut`, `buildSrgbEncodeLut`, `encodeLinearToRgbx32`, `encodeLinearToBgrx32`, `encodeLinearToRgb10A2`, `clampLinearUnit` | Add `@satisfies TEM-001-04` to every top-level symbol. |
| `WP-001-05` | `ADD TEM-002-01` | `userspace/libs/temeraire/include/temeraire/MultiRegionSurface.hpp` (`new`) | `kMaxSurfaceSegments`, `kMaxSegmentBytes`, `kMaxSurfaceBytes`, `SurfaceSegment`, `MultiRegionSurface`, `validateSurfaceLayout`, `pixelAddress` | Add `@satisfies TEM-002-01` to every top-level symbol. |
| `WP-001-06` | `ADD TEM-002-02` | `userspace/libs/temeraire/include/temeraire/RenderTarget.hpp` (`new`) | `kAllowedSamples`, `AttachmentFormat`, `RenderTargetConfig`, `RenderTarget`, `bindTarget`, `resizeTarget`, `resolveSamples` | Add `@satisfies TEM-002-02` to every top-level symbol. |
| `WP-001-07` | `ADD TEM-002-03` | `userspace/libs/temeraire/include/temeraire/DamageTracker.hpp` (`new`) | `kTileSize`, `kMaxDamageRects`, `TileRect`, `DamageBatch`, `DamageTracker`, `markTileDirty`, `coalesceDamage` | Add `@satisfies TEM-002-03` to every top-level symbol. |
| `WP-001-08` | `ADD TEM-002-04` | `userspace/libs/temeraire/src/TargetBlit.cpp` (`new`) | `readResolvedPixel`, `sampleBilinear`, `blitLinearScaled`, `copyTileToSurface` | Add `@satisfies TEM-002-04` to every top-level symbol. |

## Verification, Formal Proof, and Regression Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | `temeraire_tests` (`userspace/libs/temeraire/tests/FoundationTest.cpp`) | `TEM-001-01..04`, `TEM-002-01..04` | Non-zero executed tests, zero failures. |
| `integration` | `MultiRegionSurface` + `TargetBlit` round-trip tests in `temeraire_tests` | `TEM-002-01`, `TEM-002-04` | Segmented `3840x2160` blit and `pixel(x, y)` match exact coordinates. |
| `resilience` | Negative-path tests for `NaN`/`Inf`, singular camera axes, invalid sample counts, and segment overflow | `TEM-001-02`, `TEM-002-01`, `TEM-002-02` | All invalid inputs fail closed with unchanged prior target state. |
| `fuzz` | `userspace/libs/temeraire/verification/fuzz/fuzz_foundation.cpp` (`5000+` runs) | `TEM-001-01..03`, `TEM-002-03` | Zero `ASan`, `UBSan`, or unsigned-overflow faults. |
| `performance` | Host benchmark for `sRGB` `LUT` encode and `DamageTracker` coalescing | `TEM-001-04`, `TEM-002-03`, `TEM-002-04` | `<= 64 MB` `RSS` and coalescing under `1 ms` for `3840x2160` grid. |
| `coverage` | `gcov` on `userspace/libs/temeraire/` headers and sources | All Phase `001` leaves | `>= 90%` lines, `>= 95%` functions, `>= 70%` branches. |
| Formal Proof (`Z3`) | `userspace/libs/temeraire/verification/smt/foundation_proof.py` | `TEM-001-01`, `TEM-001-03..04`, `TEM-002-01`, `TEM-002-03` | Soundness `unsat`, valid model `sat`, relaxed-guard mutant `sat`. |
| Formal Proof (`TLA+`) | `userspace/libs/temeraire/verification/tla/RenderTargetLifecycle.tla` | `TEM-002-02` | Valid sample/resize state machine preserves attachment consistency. |
| Formal Proof (`ESBMC`) | `userspace/libs/temeraire/verification/bmc/foundation_bmc.cpp` | `TEM-001-01..03`, `TEM-002-01..04` | Passes with `--unwind` bounds and failing vacuity probe macro. |
| Shared Vanguard Gates | `ctest --test-dir build --no-tests=error --output-on-failure -R '^(webkit_format_check\|doxygen_coverage_check\|ste100_style_check\|module_dag_check\|code_standards_check)$'` | All Phase `001` files | Exit code `0`, zero violations. |
| Local Model & Proof Audit | `AGENTS.md` library-only Python script with argument `temeraire` | `TEM-001..TEM-002` | Zero orphan code and every local proof executed and verified. |

- **Phase Waivers (`11`-Discipline Matrix):** `smoke`, `security`, `usability`, and `accessibility` receive phase waivers in Phase `001` because `R1` provides foundational maths, colour, and target primitives with no user-facing diagnostics or library release packaging yet. Phase `006` closes all `11` disciplines with zero waivers.

## Risks, Mitigations, and Rollback Strategy

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| Reversed-Z projection precision drift near `farPlane = 2000 m` | Medium | Prove finite non-degenerate depth mapping in `Z3` and test near (`0.03 m`) and far (`2000 m`) planes explicitly. |
| Segment offset integer overflow when addressing `3840x2160` buffers | High | Compute offsets in `uint64_t` with checked multiplication and verify bounds in `Z3` and `ESBMC`. |
| `vanguard.toml` `satisfies_id_regex` edit breaks existing ID scans | Low | Append `TEM` strictly to the alternation group and run the five shared Vanguard gates immediately. |

- **Rollback Strategy:** Remove the `add_subdirectory(temeraire)` line from `userspace/libs/CMakeLists.txt`, remove the `TemeraireBlocks` entry from `models/sysml/architecture/system.sysml`, revert the `vanguard.toml` entries, and delete `userspace/libs/temeraire/`.

## Exit Criteria Checklist

- [x] `userspace/libs/temeraire/models/sysml/*.sysml`, `system.sysml`, and `vanguard.toml` updated first and validated.
- [x] All eight `R1` files satisfy `@satisfies`, `MISRA-M23-022`, Clean Code limits, and `<= 10` symbols per leaf.
- [x] `temeraire_tests` passes with zero failures and meets coverage floors.
- [x] `foundation_proof.py` (`Z3`), `RenderTargetLifecycle.tla` (`TLA+`), and `foundation_bmc.cpp` (`ESBMC`) pass with mutant and vacuity checks.
- [x] Five shared Vanguard gates and the library-only proof audit exit `0`.
- [x] Phase `001` commit engineering report saved under `docs/reports/commits/`.
