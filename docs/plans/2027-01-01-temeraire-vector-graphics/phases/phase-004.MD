# Phase 004: Typed Physically Based Material, Shadow, Ambient Occlusion, Probe, and Weather Passes

[Back to Plan Index](../PLAN.md) | Previous: [Phase 003](./phase-003.MD) | Next: [Phase 005](./phase-005.MD)

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `004` |
| Title | Typed Physically Based Material, Shadow, Ambient Occlusion, Probe, and Weather Passes |
| Covered Regions | `R4` |
| Prerequisite Phases | `003` |
| Assigned Requirement Deltas | `TEM-007` (`-01..-04`), `TEM-008` (`-01..-04`) |
| Status | `COMPLETED` |

## Objective

Implement precompiled, statically typed `C++23` material, lighting, shadow, half-resolution ambient occlusion (`SSAO`), interior probe, lightmap baking, sky/haze, and water/rain passes with zero runtime shader compiler. Achieve visual and mathematical feature parity with `Orion` `DetailMaps`, `ShadowMaps`, `Downlights`, `Interior` six-face linear high-dynamic-range (`HDR`) boxes, crossed-string `LightBake`, and `128x128` `RainField` puddles.

## Entry Criteria

- Phase `003` exit criteria verified and green (`Mesh3D.hpp`, `TileBinner3D.cpp`, `Raster3D.cpp`, and `Picking3D.hpp` available).
- Five shared Vanguard gates and library-only proof audit pass.

## Regions and Requirement Deltas

### Added Requirements (`ADD`)

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :---: | :--- | :--- | :--- |
| `TEM-007` | — | `R4` | The lighting subsystem shall evaluate precompiled physically based materials, directional or point-light shadows, and half-resolution ambient occlusion without runtime shader compilation. | Parent (`4` leaves) | `Z3`, `ESBMC`, `GTest` |
| `TEM-007-01` | `TEM-007` | `R4` | The material library shall validate square repeating detail layers and sample colour, roughness, tangent slope, metallic, and visibility channels. | `userspace/libs/temeraire/include/temeraire/MaterialLibrary.hpp` (`new`) | `unit`, `resilience`, `fuzz`, `coverage`, `ESBMC` |
| `TEM-007-02` | `TEM-007` | `R4` | The surface shader shall combine microfacet reflectance, unlit tinting, retroreflection, switched lamp emission, and masked foliage coverage deterministically. | `userspace/libs/temeraire/src/MaterialShading.cpp` (`new`) | `unit`, `fuzz`, `coverage`, `Z3`, `ESBMC` |
| `TEM-007-03` | `TEM-007` | `R4` | The shadow pass shall rasterise texel-stabilised directional sun depth maps, omnidirectional maps for eight point lights, and spatial downlight lookups. | `userspace/libs/temeraire/src/ShadowPass.cpp` (`new`) | `unit`, `integration`, `performance`, `coverage`, `Z3`, `ESBMC` |
| `TEM-007-04` | `TEM-007` | `R4` | The occlusion pass shall estimate half-resolution ambient visibility and short-range bounced colour from camera-space normal and depth attachments. | `userspace/libs/temeraire/src/SsaoPass.cpp` (`new`) | `unit`, `performance`, `coverage`, `ESBMC` |
| `TEM-008` | — | `R4` | The environment subsystem shall evaluate six-face interior lightmap probes, atmospheric haze, multiscale water waves, and local rain-catchment wetness. | Parent (`4` leaves) | `Z3`, `ESBMC`, `GTest` |
| `TEM-008-01` | `TEM-008` | `R4` | The interior probe evaluator shall sample up to eight six-face linear radiance boxes with three daylight apertures and vertical gap blending. | `userspace/libs/temeraire/include/temeraire/InteriorProbe.hpp` (`new`) | `unit`, `fuzz`, `resilience`, `coverage`, `Z3`, `ESBMC` |
| `TEM-008-02` | `TEM-008` | `R4` | The lightmap baker shall compute crossed-string diffuse form-factor bounces across six rectangular room faces for resolutions up to 4096 texels. | `userspace/libs/temeraire/src/LightBake.cpp` (`new`) | `unit`, `resilience`, `coverage`, `Z3`, `ESBMC` |
| `TEM-008-03` | `TEM-008` | `R4` | The sky and atmosphere pass shall render directional sun discs, cloud cover, panorama reflections, and exponential distance haze. | `userspace/libs/temeraire/src/EnvironmentPass.cpp` (`new`) | `unit`, `integration`, `coverage`, `ESBMC` |
| `TEM-008-04` | `TEM-008` | `R4` | The weather surface pass shall shade multiscale water waves, shore-depth contact fades, wet surfaces, and 128x128 rain-catchment puddles. | `userspace/libs/temeraire/src/WaterRainShading.cpp` (`new`) | `unit`, `fuzz`, `coverage`, `Z3`, `ESBMC` |

### Modified Requirements (`MODIFY`)

None.

### Deprecated Requirements (`DEPRECATE`)

None.

## Model-First `SysML` v2 and `TCB` Deltas

Apply these model updates before creating `R4` source files:

- `userspace/libs/temeraire/models/sysml/temeraire_requirements.sysml`: Add `TEM-007` (`-01..-04`) and `TEM-008` (`-01..-04`) with direct `doc /* ... */` text and `@NormativeRef`.
- `userspace/libs/temeraire/models/sysml/temeraire_architecture.sysml`: Add `ShadingAndLightingPart` wired to `TemeraireLibrary` depending on `FoundationAndTargetPart` and `Raster3DPipelinePart`.
- `userspace/libs/temeraire/models/sysml/temeraire_verification.sysml`: Add `@VerificationTrace` definitions binding every `R4` leaf to its single file, proofs, and tests.
- `verification/tcb_assumptions.md`: No change (`0 B` Ring-0 `TCB` impact; `strict_tcb_paths` preserved).

## Implementation Work Packages

Keep every function within `<= 50` body lines, `<= 5` parameters, `<= 4` nesting levels, and `<= 12` cyclomatic complexity. Keep every file within `<= 800` lines and every leaf within `<= 10` symbols.

| Work Package | Action / Requirement ID | Target File (`new`/`modified`) | Planned Symbols (`<= 10` total) | `@satisfies` Updates |
| :--- | :--- | :--- | :--- | :--- |
| `WP-004-01` | `ADD TEM-007-01` | `userspace/libs/temeraire/include/temeraire/MaterialLibrary.hpp` (`new`) | `DetailLayer`, `MaterialSample`, `MaterialLibrary`, `validateMaterialLibrary`, `sampleDetailLayer` | Add `@satisfies TEM-007-01` to every top-level symbol. |
| `WP-004-02` | `ADD TEM-007-02` | `userspace/libs/temeraire/src/MaterialShading.cpp` (`new`) | `ShadingInput`, `evaluateMicrofacetBrdf`, `evaluateRetroreflection`, `evaluateMaskedFoliage`, `shadeSurfaceSample` | Add `@satisfies TEM-007-02` to every top-level symbol. |
| `WP-004-03` | `ADD TEM-007-03` | `userspace/libs/temeraire/src/ShadowPass.cpp` (`new`) | `kMaxShadowPointLights`, `PointLightInput`, `DownlightGrid`, `buildSunShadowMap`, `buildPointShadowCubemaps`, `sampleShadowVisibility` | Add `@satisfies TEM-007-03` to every top-level symbol. |
| `WP-004-04` | `ADD TEM-007-04` | `userspace/libs/temeraire/src/SsaoPass.cpp` (`new`) | `SurfaceNormalBuffer`, `OcclusionBuffer`, `renderSurfaceNormals`, `evaluateHalfResOcclusion` | Add `@satisfies TEM-007-04` to every top-level symbol. |
| `WP-004-05` | `ADD TEM-008-01` | `userspace/libs/temeraire/include/temeraire/InteriorProbe.hpp` (`new`) | `kMaxInteriorProbes`, `InteriorProbeBox`, `InteriorQueryResult`, `validateInteriorBox`, `sampleInteriorRadiance` | Add `@satisfies TEM-008-01` to every top-level symbol. |
| `WP-004-06` | `ADD TEM-008-02` | `userspace/libs/temeraire/src/LightBake.cpp` (`new`) | `kMaxBakeResolution`, `LightBakeConfig`, `crossedStringFactor`, `bakeInteriorFaces` | Add `@satisfies TEM-008-02` to every top-level symbol. |
| `WP-004-07` | `ADD TEM-008-03` | `userspace/libs/temeraire/src/EnvironmentPass.cpp` (`new`) | `SkyConfig`, `evaluateSkyRadiance`, `samplePanoramaReflection`, `applyDistanceHaze` | Add `@satisfies TEM-008-03` to every top-level symbol. |
| `WP-004-08` | `ADD TEM-008-04` | `userspace/libs/temeraire/src/WaterRainShading.cpp` (`new`) | `kRainGridSide`, `RainCell`, `RainField`, `sampleWaterSurface`, `evaluateWetAndPuddle` | Add `@satisfies TEM-008-04` to every top-level symbol. |

## Verification, Formal Proof, and Regression Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | `temeraire_tests` (`ShadingAndEnvironmentTest.cpp`) | `TEM-007-01..04`, `TEM-008-01..04` | Non-zero executed tests, zero failures. |
| `integration` | Shadow-receiver, sky-reflection, and multi-deck `Interior` probe integration tests | `TEM-007-03`, `TEM-008-01`, `TEM-008-03` | Shadows match occluders; vertical gap blending interpolates smoothly. |
| `resilience` | Malformed `DetailMaps`, `> 8` probes, and invalid `LightBake` resolutions (`0` or `> 4096`) | `TEM-007-01`, `TEM-008-01`, `TEM-008-02` | Clean error status with zero out-of-bounds reads. |
| `fuzz` | `userspace/libs/temeraire/verification/fuzz/fuzz_shading.cpp` (`5000+` runs) | `TEM-007-01..02`, `TEM-008-01`, `TEM-008-04` | Zero `ASan`, `UBSan`, or unsigned-overflow faults. |
| `performance` | Sun/point shadow pass and half-resolution `SSAO` timing checks | `TEM-007-03`, `TEM-007-04` | Bounded allocation within `<= 64 MB` host test `RSS`. |
| `coverage` | `gcov` on `R4` files | All Phase `004` leaves | `>= 90%` lines, `>= 95%` functions, `>= 70%` branches. |
| Formal Proof (`Z3`) | `userspace/libs/temeraire/verification/smt/shading_proof.py` | `TEM-007-02..03`, `TEM-008-01..02`, `TEM-008-04` | Soundness `unsat`, valid model `sat`, relaxed-guard mutant `sat`. |
| Formal Proof (`ESBMC`) | `userspace/libs/temeraire/verification/bmc/shading_bmc.cpp` | `TEM-007-01..04`, `TEM-008-01..04` | Passes with `--unwind` bounds and failing vacuity probe macro. |
| Regression | Re-run Phase `001`..`003` tests inside `temeraire_tests` | `TEM-001..TEM-006` | Zero regressions. |
| Shared Vanguard Gates & Audit | Five shared `CTest` Vanguard gates + library-only Python audit for `temeraire` | `TEM-001..TEM-008` | Exit code `0`, zero orphan code. |

- **Phase Waivers (`11`-Discipline Matrix):** `smoke`, `security`, `usability`, and `accessibility` receive phase waivers in Phase `004` pending Phase `006` diagnostics, facade, and release checks.

## Risks, Mitigations, and Rollback Strategy

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| High-resolution `LightBake` (`4096` texels) blows test memory budget | Medium | Validate allocation ceilings before backing buffers and run unit tests at compact resolutions (`<= 64`). |
| Unbounded shadow-map shimmer during camera translation | Medium | Snap directional orthographic projection origins to shadow-map texel increments (`Z3`-verified). |
| Non-finite normal slopes in `DetailMaps` produce `NaN` specular radiance | High | Normalise safely with epsilon guard and clamp energy output before accumulation. |

- **Rollback Strategy:** Revert Phase `004` commit and remove `ShadingAndLightingPart` from `temeraire_architecture.sysml`; `R1`..`R3` stay intact.

## Exit Criteria Checklist

- [x] `R4` `SysML` v2 model updates validated first.
- [x] All eight `R4` files pass formatting, Doxygen `AST`, `ASD-STE100`, `MISRA-M23-022`, and symbol limits.
- [x] `temeraire_tests` passes `R1`..`R4` with `DetailMaps`, `ShadowMaps`, `SSAO`, `Interior`, sky, water, and rain parity.
- [x] `shading_proof.py` (`Z3`) and `shading_bmc.cpp` (`ESBMC`) pass with mutant and vacuity checks.
- [x] Five shared Vanguard gates and library-only proof audit exit `0`.
