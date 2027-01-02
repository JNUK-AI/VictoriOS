# Engineering Report: Temeraire Deep Audit Remediation

- **Date:** `2027-01-02`
- **Scope:** `57` non-report file(s), `+5321` / `-1331` lines (`Delta = +3990` LOC)

## 1. Executive Summary

This change resolves fifteen deep-audit findings (`C1` through `C7`, `P1` through `P5`, and `R1` through `R3`) in `Temeraire`.
It also expands `Temeraire` and `Diagram` documentation with reference guides and accessible `SVG` diagrams.
Fifteen new defect-escape records (`ESC-2027-012` through `ESC-2027-026`) capture root causes, fixes, and prevention context.

Three-dimensional rendering now separates per-sample pick depth from opaque depth and adds face culling with centroid multisample shading.
`RendererFacade` uses two-level tile binning with `64x64` tile-scratch buffers and fail-closed frame validation.
Two-dimensional rendering adds non-overlapping stroke expansion, multi-island glyph hole bridging, scissor clipping, and trapezoidal scanline coverage.
`TilePartition` shrinks from `261 kB` to `16.6 kB`, and `OpenClTileBackend` removes static staging memory and batches `16` tiles per dispatch.
All `19/19` unit tests, five shared Vanguard gates, and `15/15` local formal proofs passed.

## 2. Architectural and Behavioural Analysis

- **Two-dimensional pipeline:** `Path2D` clears closed-contour flag bits in `lineTo()` so `clear()` runs in constant time. `Stroke2D` emits non-overlapping offset bands for open and closed sub-paths safely under aliasing. `GlyphTriangulator` flattens index-zero quadratic curves and splices holes across multiple outer islands. `WindingRaster2D` integrates exact box-filtered trapezoidal coverage per scanline.
- **Three-dimensional pipeline:** `RenderTarget` adds `64x64` tile-scratch mode and optional pick-depth storage. `Raster3D` tracks translucent pick depth separately from opaque depth and shades once per pixel centroid. `Translucency3D` performs symmetric two-pass splitting in place with perspective-weighted midpoints. `OrionFacade` pre-validates frames before mutating targets and uses coarse-to-fine binning.
- **Shading and tile execution:** `MaterialShading`, `ShadowPass`, `SsaoPass`, `InteriorProbe`, and `LightBake` implement tangent perturbation, wet response, shadows, occlusion, probes, and baking. `EditorOverlay3D` and `InspectionPass3D` add fast grid and top-left paths. `TileExecutor` compacts worker queues into `16.6 kB`, and `OpenClTileBackend` batches `16` tiles per dispatch.
- **Documentation and escapes:** Expanded `Temeraire` and `Diagram` documentation adds `api-map.md`, `cookbook.md`, and `SVG` figures alongside escape records `ESC-2027-012` through `ESC-2027-026`.

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["userspace (42 files, +4889/-1331)"]
    Commit --> S0
    S1["verification (15 files, +432/-0)"]
    Commit --> S1
    Gate["Verification Gates"]
    S0 --> Gate
    S1 --> Gate
```

```mermaid
sequenceDiagram
    autonumber
    participant Dev as Developer or Agent
    participant Git as Git Hook or CI
    participant Gate as Vanguard Verification
    Dev->>Git: Stage changes and commit message
    Git->>Gate: Classify diff and validate report
    Gate-->>Git: PASS, EXEMPT, or FAIL verdict
    Git-->>Dev: Accept or block commit
```

## 3. Mathematical and Scientific Formulation

Perspective-correct splitting of a translucent edge between clip-space weights $w_u > 0$ and $w_v > 0$ matches the clip midpoint projection via:

$$
\alpha = \frac{w_u}{w_u + w_v}, \qquad w_{\text{mid}}^{-1} = \frac{2}{w_u + w_v}
$$

Box-filtered trapezoidal coverage integrates signed vertical edge span $\Delta y$ across pixel column $[x_p, x_p + 1]$.
It combines entry coverage $c(x_p)$ with full-row winding continuation.

Separating translucent pick depth $d_t$ from opaque depth $d_o$ picks the nearer translucent layer $d_t$.
It keeps farther translucent layer $d_{t2}$ visible whenever $d_o < d_{t2} < d_t$.

Naturally aligning pointer fields before trailing booleans packs `TileBinRasterPass` without internal padding between `pickDepth`, `shader`, and `userData`.

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 5321 - 1331 = 3990
$$

$$
\mu_L = 116.70\ \text{LOC/file}, \qquad \sigma_L = 152.02\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for temeraire-deep-audit-remediation](figures/2027-01-02-temeraire-deep-audit-remediation-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["userspace", "verification"]
    y-axis "Changed Lines" 0 --> 6220
    bar [6220, 432]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `userspace` | 42 | +4889 | -1331 | 6220 |
| `verification` | 15 | +432 | -0 | 432 |

## 5. Verification Evidence

| Command | Exit Code | Result | Metric / Timing |
| :--- | ---: | :--- | :--- |
| `temeraire_tests` | 0 | `PASS` | `19/19` tests (`1.09 s`) |
| `temeraire_asan_tests` (`ASan`/`UBSan`) | 0 | `PASS` | `19/19` tests (`1.624 s`, pre-`Path2D` `clear()` tweak) |
| `fuzz_temeraire` (`libFuzzer`) | 0 | `PASS` | `5000` runs (`0 s`, `42 MB` resident memory) |
| `webkit_format_check` (container) | 0 | `PASS` | `930` files |
| `doxygen_coverage_check` | 0 | `PASS` | `32.86 s` (`WARN_AS_ERROR`) |
| `ste100_style_check` | 0 | `PASS` | `2.93 s` |
| `module_dag_check` | 0 | `PASS` | `0.31 s` |
| `code_standards_check` | 0 | `PASS` | `0` findings (`10.06 s`) |
| `escape-check` | 0 | `PASS` | `29` records verified |
| `temeraire` local proofs (container) | 0 | `PASS` | `15/15` (`5` SMT, `4` TLA+, `6` ESBMC + vacuity) |

## 6. Risks, Limitations, and Trade-Offs

- **OpenCL hardware gap:** Host tests verify kernel dispatch and fallback through `libtemeraire_mock_opencl.so`. Real `AMD` Ellesmere `MEC` shader execution awaits GPU-host `VFIO` bring-up.
- **Sanitiser rerun scope:** `temeraire_asan_tests` ran before the two-line `Path2D.hpp` bit-clear change. That change then passed `temeraire_tests`, `fuzz_temeraire` with sanitisers, and `vector2d_bmc.cpp`.
- **Memory trade-off:** Coarse `64x64` tile-scratch mode keeps peak raster scratch bounded below `592 kB` at the cost of per-tile binning passes.
- **Rollback strategy:** Revert this commit cleanly to restore prior `Temeraire` behaviour without altering core operating-system servers or kernel code.
