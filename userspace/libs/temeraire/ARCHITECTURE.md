# Architecture — `userspace/libs/temeraire/`

`Temeraire` provides a sovereign, stateless, tile-based `C++23` two-dimensional vector and three-dimensional scene rendering library.
It supports multi-region `64x64` dirty-tile surfaces for `Dreadnought` and offscreen multisample scene rendering for `Orion`.
It contains no runtime shader compiler and allocates no heap memory inside rendering paths.

## Layered Acyclic Flow

```mermaid
flowchart LR
    R1["R1: Math, Colour & Tile Targets"] --> R2["R2: 2D Vector Paths & Glyphs"]
    R1 --> R3["R3: 3D Mesh, Raster & Picking"]
    R3 --> R4["R4: Materials, Shadows, SSAO & Weather"]
    R2 --> R5["R5: CPU SIMD & OpenCL Tile Backends"]
    R4 --> R5
    R5 --> R6["R6: Dreadnought & Orion Facades"]
```

## Coordinate Spaces and Rasterisation Rules

`Temeraire` uses right-handed camera space with `+X` right, `+Y` up, and `-Z` forward.
Projection maps the near plane to `1.0` and the far plane to `0.0` in normalised device coordinates (`NDC`).
Screen coordinates place `(0, 0)` at the top-left corner with `+Y` pointing downwards.
Triangle rasterisation follows the top-left fill rule so shared diagonals produce zero gaps and zero double fills.

![Temeraire coordinate spaces, reversed-Z depth, and top-left fill rule](docs/figures/coordinates-and-winding.svg)

## Memory Layout and Ownership Model

Callers own every pixel buffer, multisample attachment, and backing segment outside `Temeraire`.
`RenderTarget::bindTileScratch` lets `RendererFacade` run `64x64` tile-local `MSAA` scratch buffers instead of full-frame `MSAA` arrays.
`RenderTarget::arena()` returns a `const` reference so callers cannot mutate validated pointers behind the target's back.
`MultiRegionSurface` supports up to `16` segments (`<= 4 MB` each, `<= 64 MB` total).
`Rgba16Float` uses `8` bytes per pixel, whereas `Rgba8Srgb`, `Bgra8Srgb`, `Rgba8Linear`, and `Rgb10A2Linear` use `4` bytes per pixel.
`CommandList2D` implements Rule-of-Five pointer rebinding so copied or moved command lists never reference a destroyed edge pool.

![Temeraire memory layout, format stride, and edge pool ownership](docs/figures/memory-and-ownership.svg)

## 2D Vector Pipeline

```mermaid
flowchart LR
    Path["Path2D / Glyph2D"] --> Flat["Flatten Curves & Bridge Holes"]
    Flat --> Cmd["CommandList2D (m_edgePool)"]
    Cmd --> Dirty["DamageTracker (64x64 Tiles)"]
    Dirty --> Rast["WindingRaster2D (NonZero / EvenOdd)"]
    Rast --> Comp["TileCompositor2D"]
    Comp --> Blit["TargetBlit (4 B/px or 8 B/px)"]
    Blit --> Commit["DreadnoughtBridge (FrameCommit2D)"]
```

Quadratic curves flatten into at most `64` line segments per curve.
`GlyphTriangulator.cpp` uses hole-bridged ear clipping so inner glyph counters remain empty.
`DamageTracker` restricts replay to dirty `64x64` tiles and coalesces at most `32` rectangles per frame.

## 3D Scene Pipeline

```mermaid
flowchart LR
    Mesh["Mesh3D Validate & Normal Matrix"] --> Clip["Clipper3D (<= 8 Tris)"]
    Clip --> Bin["TileBinner3D (64x64 / 16x16)"]
    Bin --> Opaque["Pass 1: Opaque Raster3D (Depth Write On)"]
    Opaque --> Trans["Pass 2: Sorted Translucency3D (Depth Write Off)"]
    Trans --> Shade["Material, Shadow, SSAO & Environment"]
    Shade --> Resolve["Resolve, EditorOverlay3D & InspectionPass3D"]
    Resolve --> Out["Picking3D & TargetBlit"]
```

`validateMeshAndTransform` verifies every vertex attribute for finiteness and computes the column-major inverse-transpose normal matrix.
`RendererFacade::render` draws opaque triangles first with depth writes enabled.
It then stages translucent triangles, splits intersecting pairs, sorts back-to-front, and blends with `blendLinearOver` without depth writes.

## Execution and Commit State Machines

### OpenCL 7-Handle Lifecycle and CPU Fallback

```mermaid
stateDiagram-v2
    [*] --> CpuSimd4: Default state
    CpuSimd4 --> Acquiring: initialiseOpenClTileBackend
    Acquiring --> OpenClAccelerator: 7 handles retained
    Acquiring --> Rollback: Loader, build, or buffer fault
    Rollback --> CpuSimd4: Release acquired handles (live=0)
    OpenClAccelerator --> CpuSimd4: Dispatch fault (per-tile SIMD4 fallback)
    OpenClAccelerator --> CpuSimd4: shutdown (release 7 handles)
```

`OpenClTileBackend.cpp` retains real `OpenCL` 1.2 handles inside `OpenClTileRuntime` and executes `temeraire_shade_tile2d`.
Any fault at any acquisition stage rolls back previously created handles and restores `CpuSimd4` execution cleanly.

### Dreadnought Atomic Frame Commit

```mermaid
stateDiagram-v2
    [*] --> Draft: buildAtomicFrameCommit
    Draft --> Rejected: Bad layout, pitch, or damage bounds
    Draft --> Validated: validateFrameCommit == Ok
    Validated --> Committed: Swap commit with monotonic sequence
    Rejected --> [*]
    Committed --> [*]
```

`validateFrameCommit` enforces `pitchBytes >= width * bytesPerPixel`, pixel-stride alignment, segment ceilings, and surface-bounded damage rectangles.
Failure leaves the caller's destination `FrameCommit2D` untouched.

## Module Summary

- **Foundation and Targets (`R1`):** `Math.hpp`, `Bounds.hpp`, `Colour.hpp`, `ColourLut.cpp`, `MultiRegionSurface.hpp`, `RenderTarget.hpp`, `DamageTracker.hpp`, and `TargetBlit.cpp`.
- **Vector Geometry and Raster (`R2`):** `Path2D.hpp`, `Stroke2D.cpp`, `Glyph2D.hpp`, `GlyphTriangulator.cpp`, `CommandList2D.hpp`, `Brush2D.hpp`, `WindingRaster2D.cpp`, and `TileCompositor2D.cpp`.
- **Three-Dimensional Pipeline (`R3`):** `Mesh3D.hpp`, `Clipper3D.cpp`, `TileBinner3D.cpp`, `Raster3D.cpp`, `Picking3D.hpp`, `Translucency3D.cpp`, `EditorOverlay3D.cpp`, and `InspectionPass3D.cpp`.
- **Shading and Environment (`R4`):** `MaterialLibrary.hpp`, `MaterialShading.cpp`, `ShadowPass.cpp`, `SsaoPass.cpp`, `InteriorProbe.hpp`, `LightBake.cpp`, `EnvironmentPass.cpp`, and `WaterRainShading.cpp`.
- **Execution Backends (`R5`):** `TileExecutor.hpp`, `CpuTileBackend.cpp`, `OpenClTileBackend.cpp`, and `kernels/generic/TemeraireTiles.cl`.
- **Consumer Facades (`R6`):** `DreadnoughtBridge.hpp`, `OrionFacade.hpp`, and `Diagnostics.hpp`.

## Isolation Boundary

- Allowed dependencies: hosted `C++23` (`ISO/IEC 14882:2024`) plus sibling `compute` and `opencl` (`dlopen` only).
- Forbidden imports: `victorios/`, `herald/`, `kernel/`, `boot/`, `OpenGL`, `Vulkan`, and third-party graphics libraries.
