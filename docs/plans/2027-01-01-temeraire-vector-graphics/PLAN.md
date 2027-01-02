# Temeraire Sovereign 2D and 3D Vector Graphics Library — Multi-Phase Change Plan

## Metadata

| Field | Value |
| :--- | :--- |
| Feature Title | Temeraire Sovereign 2D and 3D Vector Graphics Library |
| Slug | `temeraire-vector-graphics` |
| Change Type | `feature` |
| Date | `2027-01-01` |
| Baseline Commit / Tag | `9515603f` (`tools/vanguard` `421a054`) |
| Capture Status | `LOCKED` |
| Total Regions | `6` |
| Requirement Deltas | `ADD: 50 (10 parents, 40 leaves), MODIFY: 0, DEPRECATE: 0` |
| Total Phases | `6` |

## Concept Brief

VictoriOS lacks a native two-dimensional and three-dimensional rendering application programming interface (`API`), and porting `OpenGL` or `Vulkan` brings unverified drivers and runtime shader compilers that conflict with minimal trusted computing base (`TCB`) rules. `Temeraire` introduces a formally verified, stateless, tile-based hosted `C++23` vector and scene rendering library under `userspace/libs/temeraire/` with zero core-system back-dependencies. It provides `64x64` dirty-tile segmented surfaces for `Dreadnought` and full offscreen physically based rendering (`PBR`), multisampling, picking, and vector lettering for `Orion`.

### Baseline Context and Compatibility Policy

- **Existing Subsystems Affected:** Additive library registration in `userspace/libs/CMakeLists.txt`, `models/sysml/architecture/system.sysml` (`ExternalUserspaceLibraries`), and `vanguard.toml` (`satisfies_id_regex`, `doxygen.ast_profiles`, `sanitisers`, and `code_standards`). Zero kernel, bootloader, `libc`, or Ring-3 server files change.
- **Downstream Consumers:** `Dreadnought` consumes multi-region `64x64` dirty-tile surfaces, linear-light `8`-bit and `10`-bit blending, paths, gradients, and glyphs. `Orion` consumes offscreen multisample `Frame` rendering, `DetailMaps` materials, `Interior` lightmap probes, shadows, ambient occlusion, sky, water, rain, entity picking, pixel readback, and planar glyph meshes.
- **Compatibility Policy:** `100%` additive. Existing VictoriOS targets, `C` library headers, and sibling libraries keep unchanged public interfaces and test results. `temeraire` lives in `namespace temeraire` (`MISRA-M23-022`) and links only hosted `C++23` (`ISO/IEC 14882:2024`) plus sibling `compute` and `opencl` with zero core-system back-dependencies.
- **`TCB` Impact:** `0 B` Ring-0 `TCB` growth and zero changes to `verification/tcb_assumptions.md`. `strict_tcb_paths` stays intact.

### Constraints (`SI` Units)

- `0 B` Ring-0 `TCB` growth; all rendering, binning, shading, and optional accelerator dispatch execute in hosted Ring-3 userspace.
- Maximum canvas size of `3840x2160` pixels addressed across at most `16` segments of `4194304 B` each (`67108864 B` total ceiling).
- At most `32` coalesced `64x64` pixel damage rectangles per submission.
- At most `16.6 ms` (`60 Hz`) CPU `SIMD` tile budget for `1920x1080` full-frame two-dimensional vector rendering and `<= 25%` dirty-tile `3840x2160` updates.
- At most `64 MB` host test resident set size (`RSS`) during verification runs.
- Statically bounded loops across curve flattening (`<= 64` segments per curve), transform/clip stack (`<= 32` levels), homogeneous clipping (`<= 8` output triangles per input triangle), translucency splitting, and worker dispatch (`<= 16` worker queues).
- Code size and quality bounds: `<= 800` lines per file (`CC-009`), `<= 50` body lines per function, `<= 5` parameters, `<= 4` nesting levels, `<= 12` cyclomatic complexity, `<= 1` implementation file and `<= 10` symbols per leaf requirement.
- Coverage floors: `gcov` `>= 90%` lines, `>= 95%` functions, and `>= 70%` branches (`>= 80%` lines and `>= 60%` branches per file).
- Zero waivers across all `11` Vanguard testing disciplines (`unit`, `smoke`, `integration`, `system`, `coverage`, `fuzz`, `performance`, `security`, `resilience`, `usability`, `accessibility`) at Phase `006` closure.

### Explicit Non-Goals

- Zero `OpenGL`, `Vulkan`, `GLSL`, or `SPIR-V` runtime compilers, loaders, or wire-compatibility shims.
- Zero Ring-0 kernel code, `DRM`, or kernel mode-setting (`KMS`) interfaces.
- Zero ambient global rendering context state; all command lists, targets, and executors pass explicitly.
- Zero window-management policy or `IPC` transport protocols inside `temeraire`.
- Zero out-of-tree commits to `../Dreadnought` or `../Orion` during the initial VictoriOS library landing.

## Regions of Effort and Impact Matrix

| Region ID | Title | Owning Files / Components | Impacted Existing IDs | New ID Range | Delta Count |
| :--- | :--- | :--- | :--- | :--- | :---: |
| `R1` | Foundation Maths, Colour Pipeline, and Multi-Region Tile Targets | `userspace/libs/temeraire/{include/temeraire,src}/{Math,Bounds,Colour,MultiRegionSurface,RenderTarget,DamageTracker}.hpp`, `{ColourLut,TargetBlit}.cpp` | None | `TEM-001`..`TEM-002` | `10` (`2`P, `8`L) |
| `R2` | Two-Dimensional Vector Path, Brush, Clip, and Glyph Lettering Engine | `userspace/libs/temeraire/{include/temeraire,src}/{Path2D,Glyph2D,CommandList2D,Brush2D}.hpp`, `{Stroke2D,GlyphTriangulator,WindingRaster2D,TileCompositor2D}.cpp` | None | `TEM-003`..`TEM-004` | `10` (`2`P, `8`L) |
| `R3` | Three-Dimensional Mesh Pipeline, Tile Rasteriser, Multisampling, Picking, and Translucency | `userspace/libs/temeraire/{include/temeraire,src}/{Mesh3D,Picking3D}.hpp`, `{Clipper3D,TileBinner3D,Raster3D,Translucency3D,EditorOverlay3D,InspectionPass3D}.cpp` | None | `TEM-005`..`TEM-006` | `10` (`2`P, `8`L) |
| `R4` | Typed Material, Shadow, Ambient Occlusion, Probe, and Weather Passes | `userspace/libs/temeraire/{include/temeraire,src}/{MaterialLibrary,InteriorProbe}.hpp`, `{MaterialShading,ShadowPass,SsaoPass,LightBake,EnvironmentPass,WaterRainShading}.cpp` | None | `TEM-007`..`TEM-008` | `10` (`2`P, `8`L) |
| `R5` | Pluggable CPU `SIMD` and Portable Accelerator Tile Execution Backends | `userspace/libs/temeraire/include/temeraire/TileExecutor.hpp`, `src/{CpuTileBackend,OpenClTileBackend}.cpp`, `kernels/generic/TemeraireTiles.cl` | None | `TEM-009` | `5` (`1`P, `4`L) |
| `R6` | Consumer Facades, Accessible Diagnostics, Build Wiring, and Vanguard Gates | `userspace/libs/temeraire/include/temeraire/{DreadnoughtBridge,OrionFacade,Diagnostics}.hpp`, `CMakeLists.txt`, `models/sysml/*.sysml`, `verification/**`, `userspace/libs/CMakeLists.txt`, `models/sysml/architecture/system.sysml`, `vanguard.toml` | None | `TEM-010` | `5` (`1`P, `4`L) |

## Internal Acyclic Module `DAG` Note

The library enforces one strict topological internal layer order inside `userspace/libs/temeraire/`:

`R1 (Math/Colour/Targets) -> { R2 (2D Vector/Glyphs), R3 (3D Mesh/Raster/Picking) -> R4 (Materials/Lighting/Weather) } -> R5 (CPU SIMD & OpenCL Tile Backends) -> R6 (Dreadnought/Orion Facades & Diagnostics)`

No layer imports headers from a later layer. The library links exclusively to hosted `C++23` and sibling `userspace/libs/compute` and `userspace/libs/opencl`.

## Phase Dependency Graph

```mermaid
flowchart LR
    P001["Phase 001: Foundation, Colour & Tile Targets"] --> P002["Phase 002: 2D Vector Paths, Brushes & Glyphs"]
    P001 --> P003["Phase 003: 3D Meshes, Tile Raster, MSAA & Picking"]
    P003 --> P004["Phase 004: Typed PBR, Shadows, SSAO & Weather"]
    P002 --> P005["Phase 005: CPU SIMD & Accelerator Tile Backends"]
    P004 --> P005
    P005 --> P006["Phase 006: Dreadnought/Orion Facades & Assurance"]
```

## Phase Index

| Phase | Title | Link | Covered Regions | Assigned Deltas | Depends On |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `001` | Foundation Mathematics, Linear Colour Pipeline, and Multi-Region Tile Targets | [Phase 001: Foundation, Colour, and Tile Targets](./phases/phase-001.MD) | `R1` | `TEM-001`..`TEM-002` (`10`) | None |
| `002` | Two-Dimensional Vector Path, Brush, Clip, and Glyph Lettering Engine | [Phase 002: 2D Vector Paths, Brushes, and Glyphs](./phases/phase-002.MD) | `R2` | `TEM-003`..`TEM-004` (`10`) | `001` |
| `003` | Three-Dimensional Mesh Pipeline, Tile Rasteriser, Multisampling, Picking, and Translucency | [Phase 003: 3D Meshes, Tile Raster, MSAA, and Picking](./phases/phase-003.MD) | `R3` | `TEM-005`..`TEM-006` (`10`) | `001` |
| `004` | Typed Physically Based Material, Shadow, Ambient Occlusion, Probe, and Weather Passes | [Phase 004: Typed PBR, Shadows, SSAO, and Weather](./phases/phase-004.MD) | `R4` | `TEM-007`..`TEM-008` (`10`) | `003` |
| `005` | Pluggable CPU `SIMD` and Portable Accelerator Tile Execution Backends | [Phase 005: CPU SIMD and Accelerator Tile Backends](./phases/phase-005.MD) | `R5` | `TEM-009` (`5`) | `002`, `004` |
| `006` | Consumer Facades, Accessible Diagnostics, Build Wiring, and Vanguard Release Assurance | [Phase 006: Dreadnought/Orion Facades and Assurance](./phases/phase-006.MD) | `R6` | `TEM-010` (`5`) | `005` |

## Master Requirements Delta Registry

| Action | Requirement ID | Parent | Region | Normative `shall` Statement | Target File (`new`/`modified`) | Verification | Phase |
| :---: | :--- | :--- | :---: | :--- | :--- | :--- | :---: |
| `ADD` | `TEM-001` | — | `R1` | The foundation subsystem shall compute deterministic floating-point transforms and linear-light colour conversions without undefined behaviour. | Parent (`4` leaves) | `Z3`, `ESBMC`, `GTest` | `001` |
| `ADD` | `TEM-001-01` | `TEM-001` | `R1` | The mathematics module shall evaluate vector, matrix, and right-handed perspective transforms with finite floating-point checks. | `userspace/libs/temeraire/include/temeraire/Math.hpp` (`new`) | `unit`, `fuzz`, `coverage`, `Z3`, `ESBMC` | `001` |
| `ADD` | `TEM-001-02` | `TEM-001` | `R1` | The bounds module shall reject non-finite coordinates, degenerate camera axes, and non-positive viewport dimensions before rendering. | `userspace/libs/temeraire/include/temeraire/Bounds.hpp` (`new`) | `unit`, `resilience`, `fuzz`, `coverage`, `ESBMC` | `001` |
| `ADD` | `TEM-001-03` | `TEM-001` | `R1` | The colour codec shall convert 8-bit, 10-bit, and half-float pixels into linear light before alpha blending. | `userspace/libs/temeraire/include/temeraire/Colour.hpp` (`new`) | `unit`, `fuzz`, `coverage`, `Z3`, `ESBMC` | `001` |
| `ADD` | `TEM-001-04` | `TEM-001` | `R1` | The transfer table shall encode linear colour channels back into target pixel formats with monotonic clamping. | `userspace/libs/temeraire/src/ColourLut.cpp` (`new`) | `unit`, `performance`, `coverage`, `Z3` | `001` |
| `ADD` | `TEM-002` | — | `R1` | The target subsystem shall manage segmented pixel surfaces, multisample attachments, and 64x64 dirty-tile damage masks. | Parent (`4` leaves) | `Z3`, `TLA+`, `ESBMC`, `GTest` | `001` |
| `ADD` | `TEM-002-01` | `TEM-002` | `R1` | The surface view shall address frames up to 3840x2160 across at most 16 segments of 4194304 B each. | `userspace/libs/temeraire/include/temeraire/MultiRegionSurface.hpp` (`new`) | `unit`, `integration`, `resilience`, `coverage`, `Z3`, `ESBMC` | `001` |
| `ADD` | `TEM-002-02` | `TEM-002` | `R1` | The render target shall bind colour, 32-bit entity identity, and floating-point depth attachments for 1, 2, 4, or 8 samples. | `userspace/libs/temeraire/include/temeraire/RenderTarget.hpp` (`new`) | `unit`, `resilience`, `coverage`, `TLA+`, `ESBMC` | `001` |
| `ADD` | `TEM-002-03` | `TEM-002` | `R1` | The damage tracker shall coalesce modified 64x64 pixel tiles into at most 32 aligned damage rectangles per submission. | `userspace/libs/temeraire/include/temeraire/DamageTracker.hpp` (`new`) | `unit`, `performance`, `fuzz`, `coverage`, `Z3`, `ESBMC` | `001` |
| `ADD` | `TEM-002-04` | `TEM-002` | `R1` | The target presenter shall read single pixels and scale resolved colour attachments bilinearly into destination surfaces. | `userspace/libs/temeraire/src/TargetBlit.cpp` (`new`) | `unit`, `integration`, `performance`, `coverage`, `ESBMC` | `001` |
| `ADD` | `TEM-003` | — | `R2` | The vector geometry engine shall construct bounded contour paths, expanded strokes, and outline glyph runs without unbounded recursion. | Parent (`4` leaves) | `Z3`, `ESBMC`, `GTest` | `002` |
| `ADD` | `TEM-003-01` | `TEM-003` | `R2` | The path builder shall flatten quadratic and cubic curve segments within a static ceiling of 64 segments per curve. | `userspace/libs/temeraire/include/temeraire/Path2D.hpp` (`new`) | `unit`, `fuzz`, `coverage`, `Z3`, `ESBMC` | `002` |
| `ADD` | `TEM-003-02` | `TEM-003` | `R2` | The stroke expander shall generate closed outlines for butt, square, and round caps with mitre-limit bevel fallback. | `userspace/libs/temeraire/src/Stroke2D.cpp` (`new`) | `unit`, `fuzz`, `resilience`, `coverage`, `Z3`, `ESBMC` | `002` |
| `ADD` | `TEM-003-03` | `TEM-003` | `R2` | The glyph shaper shall build multi-contour character outlines from validated finite control points and lay out positioned text runs. | `userspace/libs/temeraire/include/temeraire/Glyph2D.hpp` (`new`) | `unit`, `fuzz`, `resilience`, `usability`, `accessibility`, `coverage`, `ESBMC` | `002` |
| `ADD` | `TEM-003-04` | `TEM-003` | `R2` | The glyph triangulator shall tessellate closed vector glyph contours into planar triangle meshes for three-dimensional scene signage. | `userspace/libs/temeraire/src/GlyphTriangulator.cpp` (`new`) | `unit`, `integration`, `fuzz`, `coverage`, `Z3`, `ESBMC` | `002` |
| `ADD` | `TEM-004` | — | `R2` | The vector rasteriser shall shade clipped anti-aliased paths across dirty 64x64 tiles within a 16.6 ms frame budget. | Parent (`4` leaves) | `Z3`, `TLA+`, `ESBMC`, `GTest` | `002` |
| `ADD` | `TEM-004-01` | `TEM-004` | `R2` | The vector command list shall record immutable draw batches with a bounded 32-level affine transform and scissor stack. | `userspace/libs/temeraire/include/temeraire/CommandList2D.hpp` (`new`) | `unit`, `resilience`, `fuzz`, `coverage`, `TLA+`, `ESBMC` | `002` |
| `ADD` | `TEM-004-02` | `TEM-004` | `R2` | The brush evaluator shall sample solid colours, multi-stop linear gradients, and radial gradients in premultiplied linear light. | `userspace/libs/temeraire/include/temeraire/Brush2D.hpp` (`new`) | `unit`, `fuzz`, `coverage`, `Z3`, `ESBMC` | `002` |
| `ADD` | `TEM-004-03` | `TEM-004` | `R2` | The winding rasteriser shall compute analytic pixel coverage under non-zero and even-odd fill rules across binned 16x16 tiles. | `userspace/libs/temeraire/src/WindingRaster2D.cpp` (`new`) | `unit`, `fuzz`, `coverage`, `Z3`, `ESBMC` | `002` |
| `ADD` | `TEM-004-04` | `TEM-004` | `R2` | The vector tile compositor shall skip untouched 64x64 tiles and finish a 1920x1080 frame within 16.6 ms. | `userspace/libs/temeraire/src/TileCompositor2D.cpp` (`new`) | `unit`, `integration`, `performance`, `coverage`, `TLA+` | `002` |
| `ADD` | `TEM-005` | — | `R3` | The three-dimensional geometry pipeline shall validate shared triangle meshes, clip frustum boundaries, and rasterise multisampled depth-buffered tiles. | Parent (`4` leaves) | `Z3`, `ESBMC`, `GTest` | `003` |
| `ADD` | `TEM-005-01` | `TEM-005` | `R3` | The mesh container shall store immutable triangle vertex attributes and reject non-multiple-of-three vertex buffers or singular normal transforms. | `userspace/libs/temeraire/include/temeraire/Mesh3D.hpp` (`new`) | `unit`, `resilience`, `fuzz`, `coverage`, `ESBMC` | `003` |
| `ADD` | `TEM-005-02` | `TEM-005` | `R3` | The homogeneous clipper shall clip each triangle against the six view-frustum planes into at most eight output triangles. | `userspace/libs/temeraire/src/Clipper3D.cpp` (`new`) | `unit`, `fuzz`, `coverage`, `Z3`, `ESBMC` | `003` |
| `ADD` | `TEM-005-03` | `TEM-005` | `R3` | The tile binner shall assign visible screen-space triangles to 64x64 coarse tiles and 16x16 fine raster bins deterministically. | `userspace/libs/temeraire/src/TileBinner3D.cpp` (`new`) | `unit`, `performance`, `fuzz`, `coverage`, `Z3`, `ESBMC` | `003` |
| `ADD` | `TEM-005-04` | `TEM-005` | `R3` | The triangle rasteriser shall apply top-left edge rules, perspective-correct attribute interpolation, and reversed-depth multisample testing across 16x16 bins. | `userspace/libs/temeraire/src/Raster3D.cpp` (`new`) | `unit`, `fuzz`, `performance`, `coverage`, `Z3`, `ESBMC` | `003` |
| `ADD` | `TEM-006` | — | `R3` | The visibility subsystem shall resolve nearest-sample entity picking, render editor overlays, and order translucent or inspection geometry deterministically. | Parent (`4` leaves) | `Z3`, `ESBMC`, `GTest` | `003` |
| `ADD` | `TEM-006-01` | `TEM-006` | `R3` | The picking resolver shall return the nearest covered non-zero-opacity sample entity identifier or zero for background and out-of-range coordinates. | `userspace/libs/temeraire/include/temeraire/Picking3D.hpp` (`new`) | `unit`, `integration`, `fuzz`, `coverage`, `Z3`, `ESBMC` | `003` |
| `ADD` | `TEM-006-02` | `TEM-006` | `R3` | The translucency sorter shall split intersecting translucent triangles within a static split bound, sort back-to-front by centre depth, and count draws. | `userspace/libs/temeraire/src/Translucency3D.cpp` (`new`) | `unit`, `fuzz`, `resilience`, `coverage`, `Z3`, `ESBMC` | `003` |
| `ADD` | `TEM-006-03` | `TEM-006` | `R3` | The editor overlay pass shall draw the optional ground grid and selected-entity outline without writing entity picking identifiers. | `userspace/libs/temeraire/src/EditorOverlay3D.cpp` (`new`) | `unit`, `usability`, `accessibility`, `coverage`, `ESBMC` | `003` |
| `ADD` | `TEM-006-04` | `TEM-006` | `R3` | The inspection pass shall composite optional through-scene geometry using an isolated depth buffer without casting scene shadows. | `userspace/libs/temeraire/src/InspectionPass3D.cpp` (`new`) | `unit`, `integration`, `coverage`, `ESBMC` | `003` |
| `ADD` | `TEM-007` | — | `R4` | The lighting subsystem shall evaluate precompiled physically based materials, directional or point-light shadows, and half-resolution ambient occlusion without runtime shader compilation. | Parent (`4` leaves) | `Z3`, `ESBMC`, `GTest` | `004` |
| `ADD` | `TEM-007-01` | `TEM-007` | `R4` | The material library shall validate square repeating detail layers and sample colour, roughness, tangent slope, metallic, and visibility channels. | `userspace/libs/temeraire/include/temeraire/MaterialLibrary.hpp` (`new`) | `unit`, `resilience`, `fuzz`, `coverage`, `ESBMC` | `004` |
| `ADD` | `TEM-007-02` | `TEM-007` | `R4` | The surface shader shall combine microfacet reflectance, unlit tinting, retroreflection, switched lamp emission, and masked foliage coverage deterministically. | `userspace/libs/temeraire/src/MaterialShading.cpp` (`new`) | `unit`, `fuzz`, `coverage`, `Z3`, `ESBMC` | `004` |
| `ADD` | `TEM-007-03` | `TEM-007` | `R4` | The shadow pass shall rasterise texel-stabilised directional sun depth maps, omnidirectional maps for eight point lights, and spatial downlight lookups. | `userspace/libs/temeraire/src/ShadowPass.cpp` (`new`) | `unit`, `integration`, `performance`, `coverage`, `Z3`, `ESBMC` | `004` |
| `ADD` | `TEM-007-04` | `TEM-007` | `R4` | The occlusion pass shall estimate half-resolution ambient visibility and short-range bounced colour from camera-space normal and depth attachments. | `userspace/libs/temeraire/src/SsaoPass.cpp` (`new`) | `unit`, `performance`, `coverage`, `ESBMC` | `004` |
| `ADD` | `TEM-008` | — | `R4` | The environment subsystem shall evaluate six-face interior lightmap probes, atmospheric haze, multiscale water waves, and local rain-catchment wetness. | Parent (`4` leaves) | `Z3`, `ESBMC`, `GTest` | `004` |
| `ADD` | `TEM-008-01` | `TEM-008` | `R4` | The interior probe evaluator shall sample up to eight six-face linear radiance boxes with three daylight apertures and vertical gap blending. | `userspace/libs/temeraire/include/temeraire/InteriorProbe.hpp` (`new`) | `unit`, `fuzz`, `resilience`, `coverage`, `Z3`, `ESBMC` | `004` |
| `ADD` | `TEM-008-02` | `TEM-008` | `R4` | The lightmap baker shall compute crossed-string diffuse form-factor bounces across six rectangular room faces for resolutions up to 4096 texels. | `userspace/libs/temeraire/src/LightBake.cpp` (`new`) | `unit`, `resilience`, `coverage`, `Z3`, `ESBMC` | `004` |
| `ADD` | `TEM-008-03` | `TEM-008` | `R4` | The sky and atmosphere pass shall render directional sun discs, cloud cover, panorama reflections, and exponential distance haze. | `userspace/libs/temeraire/src/EnvironmentPass.cpp` (`new`) | `unit`, `integration`, `coverage`, `ESBMC` | `004` |
| `ADD` | `TEM-008-04` | `TEM-008` | `R4` | The weather surface pass shall shade multiscale water waves, shore-depth contact fades, wet surfaces, and 128x128 rain-catchment puddles. | `userspace/libs/temeraire/src/WaterRainShading.cpp` (`new`) | `unit`, `fuzz`, `coverage`, `Z3`, `ESBMC` | `004` |
| `ADD` | `TEM-009` | — | `R5` | The execution backend shall dispatch tile workloads across deterministic SIMD workers or portable GPU queues with automatic fallback and RAII cleanup. | Parent (`4` leaves) | `Z3`, `TLA+`, `ESBMC`, `GTest` | `005` |
| `ADD` | `TEM-009-01` | `TEM-009` | `R5` | The tile scheduler shall partition dirty 64x64 tiles across at most 16 worker queues without shared-tile write races. | `userspace/libs/temeraire/include/temeraire/TileExecutor.hpp` (`new`) | `unit`, `integration`, `performance`, `coverage`, `Z3`, `TLA+`, `ESBMC` | `005` |
| `ADD` | `TEM-009-02` | `TEM-009` | `R5` | The SIMD tile backend shall execute 4-wide packed pixel shading on x86_64 hosts with an identical scalar fallback. | `userspace/libs/temeraire/src/CpuTileBackend.cpp` (`new`) | `unit`, `performance`, `coverage`, `Z3`, `ESBMC` | `005` |
| `ADD` | `TEM-009-03` | `TEM-009` | `R5` | The accelerator tile backend shall fall back cleanly to SIMD execution on device failure and release every handle on teardown. | `userspace/libs/temeraire/src/OpenClTileBackend.cpp` (`new`) | `unit`, `integration`, `resilience`, `coverage`, `TLA+`, `ESBMC` | `005` |
| `ADD` | `TEM-009-04` | `TEM-009` | `R5` | Portable C99 accelerator tile kernels shall match reference colour outputs within one 8-bit step and preserve exact picking identifiers. | `userspace/libs/temeraire/kernels/generic/TemeraireTiles.cl` (`new`) | `unit`, `integration`, `fuzz`, `coverage`, `Z3` | `005` |
| `ADD` | `TEM-010` | — | `R6` | The integration subsystem shall expose zero-copy display-compositor and simulation-engine facades with accessible diagnostics and zero core-system back-dependencies. | Parent (`4` leaves) | `TLA+`, `ESBMC`, `GTest` | `006` |
| `ADD` | `TEM-010-01` | `TEM-010` | `R6` | The display-compositor bridge shall package segmented surface descriptors, colour-space tags, and coalesced 64x64 damage rectangles into one atomic frame commit. | `userspace/libs/temeraire/include/temeraire/DreadnoughtBridge.hpp` (`new`) | `unit`, `integration`, `system`, `performance`, `coverage`, `TLA+`, `ESBMC` | `006` |
| `ADD` | `TEM-010-02` | `TEM-010` | `R6` | The simulation-renderer facade shall implement offscreen multisample rendering, entity picking, pixel readback, and linear surface scaling without external graphics headers. | `userspace/libs/temeraire/include/temeraire/OrionFacade.hpp` (`new`) | `unit`, `smoke`, `integration`, `system`, `coverage`, `ESBMC` | `006` |
| `ADD` | `TEM-010-03` | `TEM-010` | `R6` | The diagnostics reporter shall emit plain-text backend, tile-damage, and frame-time summaries while supporting high-contrast zero-motion wireframe inspection. | `userspace/libs/temeraire/include/temeraire/Diagnostics.hpp` (`new`) | `unit`, `usability`, `accessibility`, `coverage`, `ESBMC` | `006` |
| `ADD` | `TEM-010-04` | `TEM-010` | `R6` | The library build shall compile under strict C++23 warnings within 64 MB test memory and pass sanitiser, fuzzer, and proof gates. | `userspace/libs/temeraire/CMakeLists.txt` (`new`) | `unit`, `smoke`, `security`, `fuzz`, `performance`, `coverage` | `006` |

## Model-First and Vanguard Library-Only Verification Handoff

Update `userspace/libs/temeraire/models/sysml/*.sysml` before editing source files in every phase. Because `Temeraire` is a hosted userspace library under `userspace/libs/`, follow the **Library-only verification** workflow in `AGENTS.md` rather than running unfiltered OS tests or QEMU suites:

1. Configure from the repository root with `BUILD_TESTING=ON` and `VICTORIOS_LIBS_BUILD_TESTS=ON`.

```bash
cmake -B build -G Ninja -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DCMAKE_C_COMPILER=/usr/bin/clang -DBUILD_TESTING=ON -DVICTORIOS_LIBS_BUILD_TESTS=ON
```

2. Build only `temeraire_tests` and execute its exact `CTest` entry.
3. Run the five shared Vanguard gates once per change:

```bash
ctest --test-dir build --no-tests=error --output-on-failure -R '^(webkit_format_check|doxygen_coverage_check|ste100_style_check|module_dag_check|code_standards_check)$'
```

4. Run Vanguard's local model, traceability, hygiene, and proof audits for `temeraire`:

```bash
PYTHONPATH=tools/vanguard python3 - temeraire <<'PY'
from pathlib import Path
import sys
from vanguard.config import load_config
from vanguard.hooks import load_hook_module
from vanguard.proof_hygiene import audit_proof_hygiene
from vanguard.proofs import run_bmc_proofs, run_smt_proofs, run_tla_checks, verify_executed_proofs
from vanguard.sysml import validate_sysml_models
from vanguard.toolchain import verify_toolchain_lock
from vanguard.traceability import audit_requirements_and_traceability, audit_zero_orphan_code

config = load_config(Path.cwd())
tools = verify_toolchain_lock(config)
models = validate_sysml_models(config, tools)
_, rows = audit_requirements_and_traceability(config, models)
audit = audit_zero_orphan_code(config, rows, Path("build/docs/doxygen/xml").resolve())
hooks = load_hook_module(config)
hooks.post_traceability_audit(config.source_root, rows, audit)
audit_proof_hygiene(config, rows)

for name in sys.argv[1:]:
    prefix = f"userspace/libs/{name}/"
    local = [row for row in rows if prefix in row["component"]]
    if not local:
        raise SystemExit(f"No verification traces for {name}")
    for kind in ("smt", "tla", "bmc"):
        directory = f"{prefix}verification/{kind}"
        config.proofs[kind + "_dirs"] = [directory] if Path(directory).is_dir() else []
        config.proofs[kind + "_globs"] = []
    results = run_smt_proofs(config, tools) + run_tla_checks(config, tools) + run_bmc_proofs(config, tools)
    verify_executed_proofs(local, {result["file"] for result in results})
PY
```

5. Scaffold the phase commit engineering report when committing substantive changes:

```bash
python3 tools/vanguard/vanguard.py commit-report . --init --staged --slug temeraire-vector-graphics
```
