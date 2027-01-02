# VictoriOS `Temeraire` sovereign 2D and 3D vector graphics library

## Executive Summary

This change delivers `userspace/libs/temeraire/` across all six planned implementation phases (`R1` through `R6`).
`Temeraire` gives VictoriOS a stateless, tile-based hosted C++23 vector and scene rendering library without porting `OpenGL` or `Vulkan`.
`Z3` `SMT` and `TLA+` models check mathematical and lifecycle specifications, while `ESBMC`, sanitisers, `libFuzzer`, and `GTest` verify bounded C++23 code.
The library provides segmented `64x64` dirty-tile surfaces for `Dreadnought` and physically based rendering (`PBR`), multisampling, entity picking, and signage for `Orion`.
It adds `0 B` to the Ring-0 trusted computing base (`TCB`) and keeps zero back-dependencies on core operating system headers.
All unit, sanitiser, fuzzer, coverage, formatting, `ASD-STE100`, code-standards, `SysML` v2, `Z3`, `TLA+`, and `ESBMC` gates pass.

## Architecture and behaviour

`Temeraire` executes entirely in hosted Ring-3 userspace under `namespace temeraire` (`MISRA-M23-022`).
It links only optional sibling `opencl` for runtime-probed acceleration and falls back cleanly to portable CPU `SIMD` (`SSE2`) or scalar execution.
Typed C++23 shader callbacks and ahead-of-time (`AOT`) embedded `OpenCL` kernels replace runtime `GLSL` or `SPIR-V` compilers.

```mermaid
flowchart LR
    Scene["Client Scene & Vector Commands"] --> Bridge["DreadnoughtBridge & OrionFacade"]
    Bridge --> Geom["Paths, Strokes, Glyphs & Frustum Clipper"]
    Geom --> Bins["64x64 Coarse & 16x16 Fine Tile Bins"]
    Bins --> Shade["Typed PBR, Shadows, SSAO, Sky & Water"]
    Shade --> Exec["TileExecutor (CPU SIMD4 or OpenCL)"]
    Exec --> Target["MultiRegionSurface & R32UI Pick Target"]
```

```mermaid
stateDiagram-v2
    [*] --> Idle
    Idle --> Staging: "StageValid (sequence < 4)"
    Idle --> Idle: "ResetEpoch (sequence = 4)"
    Staging --> Committed: "PublishCommit (sequence + 1)"
    Committed --> Idle: "RetireCommit (clear counts)"
```

## Mathematical analysis

Let $n > 0\text{ m}$ and $f > n$ denote the near and far camera clipping planes, and let $z_{\text{eye}}$ denote eye-space depth.
The right-handed reversed-Z perspective projection maps $z_{\text{eye}} = -n \mapsto 1$ and $z_{\text{eye}} = -f \mapsto 0$ for uniform floating-point precision:

$$
z_{\text{ndc}}(z_{\text{eye}}) = \frac{n}{f - n} + \frac{f \cdot n}{(f - n)\,(-z_{\text{eye}})}
$$

All compositing operates in premultiplied linear light before monotonic `sRGB` lookup-table (`LUT`) encoding, clamping incoming opacity $\alpha_s \in [0, 1]$:

$$
C_{\text{out}} = C_s + (1 - \alpha_s)\,C_d, \qquad \alpha_{\text{out}} = \alpha_s + (1 - \alpha_s)\,\alpha_d
$$

## Quantitative findings

```mermaid
xychart-beta
    title "Measured SI budget utilisation (percentage of ceiling)"
    x-axis ["1080p SIMD (ms)", "Peak RSS (MB)", "Line cov (pct)", "Branch cov (pct)"]
    y-axis "Percent" 0 --> 100
    bar [18.4, 79.4, 93.6, 71.3]
```

Measured release `-O3` execution completed one `1920x1080` `1x` aliased `SIMD` frame in `3.06 ms` (`18.4%` of the `16.6 ms` ceiling).
Peak resident set size (`RSS`) reached `50.84 MB` (`79.4%` of the `64 MB` ceiling).
Aggregate `gcov` coverage across all `37` files reached `93.56%` lines (`2034/2174`), `100.00%` functions (`190/190`), and `71.27%` branches (`1089/1528`).
Every single file met or exceeded the `80%` line and `60%` branch per-file floors.

## Self-review bug fixes

Adversarial review, sanitiser runs, and formal verification caught and fixed eight concrete defects before landing:

1. **Screen-space triangle winding:** Fixed `+Y`-down screen winding signs in `Raster3D.cpp` and `InspectionPass3D.cpp` so front-facing quads rasterise without cracks.
2. **Non-finite coordinate and `UV` casts:** Added finite range clamps before integer conversion in `CommandList2D.hpp`, `OrionFacade.hpp`, `ShadowPass.cpp`, and `MaterialLibrary.hpp`.
3. **General translucent pair splitting:** Updated `trySplitFirstIntersection` in `Translucency3D.cpp` to search all `(i, j)` pairs instead of only `(0, 1)`.
4. **Shared edge pool:** Replaced embedded `Path2D` fields with a shared edge pool, shrinking `CommandList2D` from `2.1 MB` to `38 kB`.
5. **Target blit damage dimension guard:** Added `damage.width()` and `damage.height()` validation inside `TargetBlit.cpp` after `ESBMC` caught the missing check.
6. **Bounded commit epoch liveness:** Added `ResetEpoch` and `sequence < 4` gating in `AtomicFrameCommit.tla` to eliminate a `TLC` deadlock at epoch wrap.
7. **Leaf fan-out and clean-code limits:** Consolidated `Math.hpp`, `MultiRegionSurface.hpp`, and `Raster3D.cpp` helpers to satisfy `<= 10` symbols per leaf and complexity `<= 12`.
8. **Missing-brace light initialisation:** Fixed `PointLightInput` initialisers in `TemeraireTest.cpp` caught by Clang `-Werror,-Wmissing-braces`.

## Verification evidence

- **Unit tests (`temeraire_tests`):** Verify 2D/3D rendering, `Rgba16Float` surfaces, hole-bridged glyphs, translucent blending, inverse-transpose normals, and mock `OpenCL` parity.
- **Sanitisers and fuzzer:** Pass under `ASan`, `UBSan`, and unsigned-integer-overflow; `fuzz_temeraire` passes `5000` runs within the `RSS` ceiling.
- **Static gates:** Pass `format`, `ste100`, `code-standards` (including `MISRA-M23-046` and `MISRA-M23-047`), and `dag`.
- **Traceability and hygiene:** Validate `SysML` v2 models via `syster`, requirement citations, zero orphan symbols, and `SMT_INLINE_TAUTOLOGY` proof hygiene.
- **Specification and bounded C++23 checks:** `Z3` `SMT` and `TLA+`/`TLC` check specification invariants; `ESBMC` harnesses with `VANGUARD_VACUITY_PROBE` check bounded C++23 paths.

## Risks and limits

`OpenClTileBackend.cpp` owns real `OpenCL` 1.2 context, queue, program, kernel, and buffer handles and dispatches `temeraire_shade_tile2d` when an `ICD` device exists.
When no `OpenCL` platform or device is available, `OpenClTileBackend.cpp` releases partial handles and falls back deterministically to CPU `SIMD4`.
Out-of-tree integration into `../Dreadnought` and `../Orion` remains outside this initial VictoriOS landing commit.
Re-run the pinned Podman verification container after changing public headers, `SysML` models, or proof harnesses.
