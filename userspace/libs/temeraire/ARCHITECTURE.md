# Architecture — `userspace/libs/temeraire/`

`Temeraire` provides a sovereign, stateless, tile-based `C++23` two-dimensional vector and three-dimensional scene rendering library under `userspace/libs/temeraire/`.
It supports multi-region `64x64` dirty-tile surfaces for `Dreadnought` and offscreen multisample scene rendering for `Orion` with zero runtime shader compiler.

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
