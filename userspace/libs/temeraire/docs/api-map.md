# Header and Implementation Map — `userspace/libs/temeraire/`

Use this map to locate exact types, invariants, requirement tags, and formal proofs without scanning all `37` source files.

## Public Headers (`include/temeraire/`)

| Layer | Header | Primary Types / Entry Points | Key Preconditions and Invariants | Requirements | Proofs (`SMT` / `ESBMC` / `TLA+`) |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `R1` | `Math.hpp` | `Vec2`, `Vec3`, `Vec4`, `Mat4`, `Transform3D`, `CameraView` | Right-handed column-major matrices; reversed-Z projection maps `-near -> 1`, `-far -> 0` | `TEM-001-01` | `foundation_proof.py`, `foundation_bmc.cpp` |
| `R1` | `Bounds.hpp` | `Status`, `ViewportBounds`, `kMaxCanvasWidth`, `kMaxCanvasHeight` | Canvas bounded to `3840x2160`; rejects zero, negative, and non-finite bounds | `TEM-001-02` | `foundation_bmc.cpp` |
| `R1` | `Colour.hpp` | `PixelFormat`, `LinearRgba`, `Rgba8`, `bytesPerPixel` | `4 B/px` for `8`-bit/`10`-bit formats; `8 B/px` for `Rgba16Float`; `0` for invalid enums | `TEM-001-03` | `foundation_proof.py`, `foundation_bmc.cpp` |
| `R1` | `MultiRegionSurface.hpp` | `SurfaceSegment`, `SegmentAddress`, `MultiRegionSurface`, `validateSurfaceLayout` | `<= 16` segments, `<= 4 MB` each, `<= 64 MB` total; `pitchBytes >= W * bpp` and aligned | `TEM-002-01`, `TEM-002-05` | `foundation_proof.py`, `foundation_bmc.cpp` |
| `R1` | `RenderTarget.hpp` | `AttachmentArena`, `RenderTarget`, `isValidSampleCount`, `kTileScratchPixels` | Samples in `{1, 2, 4, 8}`; full-frame or `64x64` `bindTileScratch`; `arena()` is `const`-only | `TEM-002-02` | `foundation_bmc.cpp`, `RenderTargetLifecycle.tla` |
| `R1` | `DamageTracker.hpp` | `TileRect`, `DamageBatch`, `DamageTracker`, `kTileSize` (`64`) | `<= 60x34` tiles (`2040` max); coalesces to `<= 32` aligned rectangles | `TEM-002-03` | `foundation_proof.py`, `foundation_bmc.cpp` |
| `R2` | `Path2D.hpp` | `Edge2D`, `LineCap`, `LineJoin`, `StrokeStyle`, `Path2D` | Finite coordinates; `<= 64` segments/curve; `<= 1024` edges; tracks `close()` flags | `TEM-003-01`, `TEM-003-02` | `vector2d_proof.py`, `vector2d_bmc.cpp` |
| `R2` | `Glyph2D.hpp` | `GlyphControlPoint`, `GlyphContour`, `GlyphOutline`, `PlanarGlyphTriangle`, `kMaxTextRunLength` | `<= 32` points/contour, `<= 8` contours, `<= 128` chars/run, `<= 128` triangles | `TEM-003-03`, `TEM-003-04` | `vector2d_bmc.cpp` |
| `R2` | `CommandList2D.hpp` | `FillRule`, `Affine2D`, `ScissorRect`, `DrawCommand2D`, `CommandList2D` | `<= 32` stack depth, `<= 64` commands; scissor-clipped bounds; Rule-of-Five rebind | `TEM-004-01`, `TEM-004-03` | `vector2d_bmc.cpp`, `CommandStack2D.tla` |
| `R2` | `Brush2D.hpp` | `BrushKind`, `GradientStop`, `Brush2D`, `sampleGradientStops` | `<= 8` stops in premultiplied linear space; clamps parameter `t` into `[0, 1]` | `TEM-004-02` | `vector2d_proof.py`, `vector2d_bmc.cpp` |
| `R3` | `Mesh3D.hpp` | `CullMode`, `Vertex3D`, `DrawSubmission3D`, `TileBinRasterPass`, `validateMeshAndTransform` | Finite vertex attributes; inverse-transpose normal matrix; face culling; centroid `MSAA` | `TEM-005-01`, `TEM-005-04` | `raster3d_bmc.cpp` |
| `R3` | `Picking3D.hpp` | `TranslucentEntry`, `TranslucentBatch`, `sortAndSplitTranslucentBatch`, `InspectionLayerView` | `<= 64` translucent splits; separate pick-depth tracking; rejects null non-empty layers | `TEM-006-01`..`04` | `raster3d_proof.py`, `raster3d_bmc.cpp` |
| `R4` | `MaterialLibrary.hpp` | `DetailLayerView`, `ShadingContext`, `ShadowMapSet`, `rasteriseShadowCasters`, `OcclusionOutput` | Tangent slopes, wetness, `<= 8` shadow lights, light-space sun projection, `SSAO` | `TEM-007-01`..`04` | `shading_bmc.cpp` |
| `R4` | `InteriorProbe.hpp` | `InteriorProbeBox`, `LightBakeConfig`, `sampleInteriorRadianceDirectional`, `RainCell` | Six multi-texel faces with extinction; 3D crossed-string room bake up to `4096` | `TEM-008-01`..`04` | `shading_proof.py`, `shading_bmc.cpp` |
| `R5` | `TileExecutor.hpp` | `BackendKind`, `TileCoord`, `WorkerTileQueue`, `TilePartition`, `resolvePickOpenClWithFallback` | `<= 16` slices in compact `<= 17 kB` `TilePartition`; batched `OpenCL` kernels | `TEM-009-01`, `TEM-009-03` | `tile_backend_proof.py`, `tile_backend_bmc.cpp`, `TileBackendLifecycle.tla` |
| `R6` | `DreadnoughtBridge.hpp` | `ColourSpaceTag`, `CommitSegmentDesc`, `FrameCommit2D`, `validateFrameCommit`, `buildAtomicFrameCommit` | Validates `bytesPerPixelForColourSpace`, pitch, alignment, damage bounds, and size match | `TEM-010-01` | `facade_bmc.cpp`, `AtomicFrameCommit.tla` |
| `R6` | `OrionFacade.hpp` | `SceneFrame3D`, `RendererFacade` | Fail-closed tile-binned render, `bindTileScratchTarget`, camera-ray sky, and picking | `TEM-010-02` | `facade_bmc.cpp` |
| `R6` | `Diagnostics.hpp` | `InspectionMode`, `FrameDiagnostics`, `formatDiagnosticsText`, `backendKindLabel` | Bounded text formatting with zero heap allocation | `TEM-010-03` | `facade_bmc.cpp` |

## Source Files (`src/` and `kernels/`)

| Source / Kernel | Role | Requirement | Proofs |
| :--- | :--- | :--- | :--- |
| `src/ColourLut.cpp` | Lookup table conversion plus `Rgba16Float` `64`-bit encode and decode | `TEM-001-04` | `foundation_proof.py`, `foundation_bmc.cpp` |
| `src/TargetBlit.cpp` | Bilinear resolve blit supporting `4 B/px` and `8 B/px` surfaces | `TEM-002-04` | `foundation_bmc.cpp` |
| `src/Stroke2D.cpp` | Path stroke expansion with butt, square, round caps and joins | `TEM-003-02` | `vector2d_proof.py`, `vector2d_bmc.cpp` |
| `src/GlyphTriangulator.cpp` | Quadratic flattening and hole-bridged ear clipping | `TEM-003-04` | `vector2d_proof.py`, `vector2d_bmc.cpp` |
| `src/WindingRaster2D.cpp` | `16x16` micro-tile coverage rasterisation (`NonZero` and `EvenOdd`) | `TEM-004-03` | `vector2d_proof.py`, `vector2d_bmc.cpp` |
| `src/TileCompositor2D.cpp` | Dirty-tile replay of `CommandList2D` into `RenderTarget` | `TEM-004-04` | `vector2d_bmc.cpp`, `CommandStack2D.tla` |
| `src/Clipper3D.cpp` | Homogeneous frustum clipping into bounded triangle fans | `TEM-005-02` | `raster3d_proof.py`, `raster3d_bmc.cpp` |
| `src/TileBinner3D.cpp` | Coarse `64x64` and fine `16x16` triangle binning (`<= 256` entries) | `TEM-005-03` | `raster3d_proof.py`, `raster3d_bmc.cpp` |
| `src/Raster3D.cpp` | Opaque depth-write and translucent `blendLinearOver` rasterisation | `TEM-005-04` | `raster3d_proof.py`, `raster3d_bmc.cpp` |
| `src/Translucency3D.cpp` | Multi-pair splitting and back-to-front translucent batch sorting | `TEM-006-02` | `raster3d_proof.py`, `raster3d_bmc.cpp` |
| `src/EditorOverlay3D.cpp` | Ground grid and selection highlight overlay pass | `TEM-006-03` | `raster3d_bmc.cpp` |
| `src/InspectionPass3D.cpp` | Through-scene inspection pass rejecting null non-empty layers | `TEM-006-04` | `raster3d_bmc.cpp` |
| `src/MaterialShading.cpp` | Surface shading with detail layers and retroreflection | `TEM-007-02` | `shading_proof.py`, `shading_bmc.cpp` |
| `src/ShadowPass.cpp` | Shadow-map evaluation across bounded light sets | `TEM-007-03` | `shading_proof.py`, `shading_bmc.cpp` |
| `src/SsaoPass.cpp` | Screen-space ambient occlusion (`SSAO`) calculation | `TEM-007-04` | `shading_bmc.cpp` |
| `src/LightBake.cpp` | Bounded interior probe light baking | `TEM-008-02` | `shading_proof.py`, `shading_bmc.cpp` |
| `src/EnvironmentPass.cpp` | Sky radiance and atmosphere background pass | `TEM-008-03` | `shading_bmc.cpp` |
| `src/WaterRainShading.cpp` | Weather surface wetting and rain cell shading | `TEM-008-04` | `shading_proof.py`, `shading_bmc.cpp` |
| `src/CpuTileBackend.cpp` | Scalar and four-wide `SIMD` CPU tile shading | `TEM-009-02` | `tile_backend_proof.py`, `tile_backend_bmc.cpp` |
| `src/OpenClTileBackend.cpp` | `7`-handle `OpenCL` 1.2 runtime, rollback, and CPU fallback | `TEM-009-03` | `tile_backend_proof.py`, `TileBackendLifecycle.tla` |
| `kernels/generic/TemeraireTiles.cl` | Portable `OpenCL` C 1.2 tile shading kernel | `TEM-009-04` | `tile_backend_proof.py` |
