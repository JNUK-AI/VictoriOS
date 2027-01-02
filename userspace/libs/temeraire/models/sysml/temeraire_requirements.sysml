package TemeraireRequirements {
    doc /* Normative requirements for the sovereign C++23 2D and 3D vector graphics library under userspace/libs/temeraire/. */
    private import VictoriosNormativeRef::*;

    requirement def <'TEM-001'> FoundationMathsAndColour {
        doc /* The foundation subsystem shall compute deterministic floating-point transforms and linear-light colour conversions without undefined behaviour. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 001";
            clause = "TEM-001";
            normType = "shall";
        }
        requirement <'TEM-001-01'> mathTransforms : MathTransformsReq;
        requirement <'TEM-001-02'> boundsValidation : BoundsValidationReq;
        requirement <'TEM-001-03'> colourCodec : ColourCodecReq;
        requirement <'TEM-001-04'> colourLut : ColourLutReq;
    }

    requirement def <'TEM-001-01'> MathTransformsReq {
        doc /* The mathematics module shall evaluate vector, matrix, and right-handed perspective transforms with finite floating-point checks. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 001";
            clause = "TEM-001-01";
            normType = "shall";
        }
    }

    requirement def <'TEM-001-02'> BoundsValidationReq {
        doc /* The bounds module shall reject non-finite coordinates, degenerate camera axes, and non-positive viewport dimensions before rendering. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 001";
            clause = "TEM-001-02";
            normType = "shall";
        }
    }

    requirement def <'TEM-001-03'> ColourCodecReq {
        doc /* The colour codec shall convert 8-bit, 10-bit, and half-float pixels into linear light before alpha blending. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 001";
            clause = "TEM-001-03";
            normType = "shall";
        }
    }

    requirement def <'TEM-001-04'> ColourLutReq {
        doc /* The transfer table shall encode linear colour channels back into target pixel formats with monotonic clamping. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 001";
            clause = "TEM-001-04";
            normType = "shall";
        }
    }

    requirement def <'TEM-002'> MultiRegionTargetsAndDamage {
        doc /* The target subsystem shall manage segmented pixel surfaces, multisample attachments, and 64x64 dirty-tile damage masks. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 001";
            clause = "TEM-002";
            normType = "shall";
        }
        requirement <'TEM-002-01'> multiRegionSurface : MultiRegionSurfaceReq;
        requirement <'TEM-002-02'> renderTarget : RenderTargetReq;
        requirement <'TEM-002-03'> damageTracker : DamageTrackerReq;
        requirement <'TEM-002-04'> targetBlit : TargetBlitReq;
        requirement <'TEM-002-05'> halfFloatSurface : HalfFloatSurfaceAccessReq;
    }

    requirement def <'TEM-002-01'> MultiRegionSurfaceReq {
        doc /* The surface view shall address frames up to 3840x2160 across at most 16 segments of 4194304 B each. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 001";
            clause = "TEM-002-01";
            normType = "shall";
        }
    }

    requirement def <'TEM-002-02'> RenderTargetReq {
        doc /* The render target shall bind colour, 32-bit entity identity, and floating-point depth attachments for 1, 2, 4, or 8 samples. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 001";
            clause = "TEM-002-02";
            normType = "shall";
        }
    }

    requirement def <'TEM-002-03'> DamageTrackerReq {
        doc /* The damage tracker shall coalesce modified 64x64 pixel tiles into at most 32 aligned damage rectangles per submission. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 001";
            clause = "TEM-002-03";
            normType = "shall";
        }
    }

    requirement def <'TEM-002-04'> TargetBlitReq {
        doc /* The target presenter shall read single pixels and scale resolved colour attachments bilinearly into destination surfaces. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 001";
            clause = "TEM-002-04";
            normType = "shall";
        }
    }

    requirement def <'TEM-002-05'> HalfFloatSurfaceAccessReq {
        doc /* The surface view shall read and write 64-bit half-float pixels across 8-byte-aligned segments without cross-segment straddling. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 001";
            clause = "TEM-002-05";
            normType = "shall";
        }
    }

    requirement def <'TEM-003'> VectorPathsStrokesAndGlyphs {
        doc /* The vector geometry engine shall construct bounded contour paths, expanded strokes, and outline glyph runs without unbounded recursion. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 002";
            clause = "TEM-003";
            normType = "shall";
        }
        requirement <'TEM-003-01'> pathFlatten : PathFlattenReq;
        requirement <'TEM-003-02'> strokeExpand : StrokeExpandReq;
        requirement <'TEM-003-03'> glyphShape : GlyphShapeReq;
        requirement <'TEM-003-04'> glyphTriangulate : GlyphTriangulateReq;
    }

    requirement def <'TEM-003-01'> PathFlattenReq {
        doc /* The path builder shall flatten quadratic and cubic curve segments within a static ceiling of 64 segments per curve. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 002";
            clause = "TEM-003-01";
            normType = "shall";
        }
    }

    requirement def <'TEM-003-02'> StrokeExpandReq {
        doc /* The stroke expander shall generate closed outlines for butt, square, and round caps with mitre-limit bevel fallback. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 002";
            clause = "TEM-003-02";
            normType = "shall";
        }
    }

    requirement def <'TEM-003-03'> GlyphShapeReq {
        doc /* The glyph shaper shall build multi-contour character outlines from validated finite control points and lay out positioned text runs. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 002";
            clause = "TEM-003-03";
            normType = "shall";
        }
    }

    requirement def <'TEM-003-04'> GlyphTriangulateReq {
        doc /* The glyph triangulator shall tessellate closed vector glyph contours into planar triangle meshes for three-dimensional scene signage. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 002";
            clause = "TEM-003-04";
            normType = "shall";
        }
    }

    requirement def <'TEM-004'> TileVectorRasterAndBrushes {
        doc /* The vector rasteriser shall shade clipped anti-aliased paths across dirty 64x64 tiles within a 16.6 ms frame budget. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 002";
            clause = "TEM-004";
            normType = "shall";
        }
        requirement <'TEM-004-01'> commandList : CommandListReq;
        requirement <'TEM-004-02'> brushEval : BrushEvalReq;
        requirement <'TEM-004-03'> windingRaster : WindingRasterReq;
        requirement <'TEM-004-04'> tileCompositor : TileCompositorReq;
    }

    requirement def <'TEM-004-01'> CommandListReq {
        doc /* The vector command list shall record immutable draw batches with a bounded 32-level affine transform and scissor stack. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 002";
            clause = "TEM-004-01";
            normType = "shall";
        }
    }

    requirement def <'TEM-004-02'> BrushEvalReq {
        doc /* The brush evaluator shall sample solid colours, multi-stop linear gradients, and radial gradients in premultiplied linear light. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 002";
            clause = "TEM-004-02";
            normType = "shall";
        }
    }

    requirement def <'TEM-004-03'> WindingRasterReq {
        doc /* The winding rasteriser shall compute analytic pixel coverage under non-zero and even-odd fill rules across binned 16x16 tiles. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 002";
            clause = "TEM-004-03";
            normType = "shall";
        }
    }

    requirement def <'TEM-004-04'> TileCompositorReq {
        doc /* The vector tile compositor shall skip untouched 64x64 tiles and finish a 1920x1080 frame within 16.6 ms. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 002";
            clause = "TEM-004-04";
            normType = "shall";
        }
    }

    requirement def <'TEM-005'> MeshClippingBinningAndRaster {
        doc /* The three-dimensional geometry pipeline shall validate shared triangle meshes, clip frustum boundaries, and rasterise multisampled depth-buffered tiles. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 003";
            clause = "TEM-005";
            normType = "shall";
        }
        requirement <'TEM-005-01'> meshContainer : MeshContainerReq;
        requirement <'TEM-005-02'> clipper3d : Clipper3DReq;
        requirement <'TEM-005-03'> tileBinner3d : TileBinner3DReq;
        requirement <'TEM-005-04'> raster3d : Raster3DReq;
    }

    requirement def <'TEM-005-01'> MeshContainerReq {
        doc /* The mesh container shall store immutable triangle vertex attributes and reject non-multiple-of-three vertex buffers or singular normal transforms. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 003";
            clause = "TEM-005-01";
            normType = "shall";
        }
    }

    requirement def <'TEM-005-02'> Clipper3DReq {
        doc /* The homogeneous clipper shall clip each triangle against the six view-frustum planes into at most eight output triangles. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 003";
            clause = "TEM-005-02";
            normType = "shall";
        }
    }

    requirement def <'TEM-005-03'> TileBinner3DReq {
        doc /* The tile binner shall assign visible screen-space triangles to 64x64 coarse tiles and 16x16 fine raster bins deterministically. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 003";
            clause = "TEM-005-03";
            normType = "shall";
        }
    }

    requirement def <'TEM-005-04'> Raster3DReq {
        doc /* The triangle rasteriser shall apply top-left edge rules, perspective-correct attribute interpolation, and reversed-depth multisample testing across 16x16 bins. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 003";
            clause = "TEM-005-04";
            normType = "shall";
        }
    }

    requirement def <'TEM-006'> PickingOverlaysAndTranslucency {
        doc /* The visibility subsystem shall resolve nearest-sample entity picking, render editor overlays, and order translucent or inspection geometry deterministically. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 003";
            clause = "TEM-006";
            normType = "shall";
        }
        requirement <'TEM-006-01'> picking3d : Picking3DReq;
        requirement <'TEM-006-02'> translucency3d : Translucency3DReq;
        requirement <'TEM-006-03'> editorOverlay : EditorOverlayReq;
        requirement <'TEM-006-04'> inspectionPass : InspectionPassReq;
    }

    requirement def <'TEM-006-01'> Picking3DReq {
        doc /* The picking resolver shall return the nearest covered non-zero-opacity sample entity identifier or zero for background and out-of-range coordinates. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 003";
            clause = "TEM-006-01";
            normType = "shall";
        }
    }

    requirement def <'TEM-006-02'> Translucency3DReq {
        doc /* The translucency sorter shall split intersecting translucent triangles within a static split bound, sort back-to-front by centre depth, and count draws. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 003";
            clause = "TEM-006-02";
            normType = "shall";
        }
    }

    requirement def <'TEM-006-03'> EditorOverlayReq {
        doc /* The editor overlay pass shall draw the optional ground grid and selected-entity outline without writing entity picking identifiers. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 003";
            clause = "TEM-006-03";
            normType = "shall";
        }
    }

    requirement def <'TEM-006-04'> InspectionPassReq {
        doc /* The inspection pass shall composite optional through-scene geometry using an isolated depth buffer without casting scene shadows. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 003";
            clause = "TEM-006-04";
            normType = "shall";
        }
    }

    requirement def <'TEM-007'> TypedMaterialsShadowsAndOcclusion {
        doc /* The lighting subsystem shall evaluate precompiled physically based materials, directional or point-light shadows, and half-resolution ambient occlusion without runtime shader compilation. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 004";
            clause = "TEM-007";
            normType = "shall";
        }
        requirement <'TEM-007-01'> materialLibrary : MaterialLibraryReq;
        requirement <'TEM-007-02'> materialShading : MaterialShadingReq;
        requirement <'TEM-007-03'> shadowPass : ShadowPassReq;
        requirement <'TEM-007-04'> ssaoPass : SsaoPassReq;
    }

    requirement def <'TEM-007-01'> MaterialLibraryReq {
        doc /* The material library shall validate square repeating detail layers and sample colour, roughness, tangent slope, metallic, and visibility channels. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 004";
            clause = "TEM-007-01";
            normType = "shall";
        }
    }

    requirement def <'TEM-007-02'> MaterialShadingReq {
        doc /* The surface shader shall combine microfacet reflectance, unlit tinting, retroreflection, switched lamp emission, and masked foliage coverage deterministically. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 004";
            clause = "TEM-007-02";
            normType = "shall";
        }
    }

    requirement def <'TEM-007-03'> ShadowPassReq {
        doc /* The shadow pass shall rasterise texel-stabilised directional sun depth maps, omnidirectional maps for eight point lights, and spatial downlight lookups. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 004";
            clause = "TEM-007-03";
            normType = "shall";
        }
    }

    requirement def <'TEM-007-04'> SsaoPassReq {
        doc /* The occlusion pass shall estimate half-resolution ambient visibility and short-range bounced colour from camera-space normal and depth attachments. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 004";
            clause = "TEM-007-04";
            normType = "shall";
        }
    }

    requirement def <'TEM-008'> InteriorProbesSkyAndWeather {
        doc /* The environment subsystem shall evaluate six-face interior lightmap probes, atmospheric haze, multiscale water waves, and local rain-catchment wetness. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 004";
            clause = "TEM-008";
            normType = "shall";
        }
        requirement <'TEM-008-01'> interiorProbe : InteriorProbeReq;
        requirement <'TEM-008-02'> lightBake : LightBakeReq;
        requirement <'TEM-008-03'> environmentPass : EnvironmentPassReq;
        requirement <'TEM-008-04'> waterRain : WaterRainReq;
    }

    requirement def <'TEM-008-01'> InteriorProbeReq {
        doc /* The interior probe evaluator shall sample up to eight six-face linear radiance boxes with three daylight apertures and vertical gap blending. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 004";
            clause = "TEM-008-01";
            normType = "shall";
        }
    }

    requirement def <'TEM-008-02'> LightBakeReq {
        doc /* The lightmap baker shall compute crossed-string diffuse form-factor bounces across six rectangular room faces for resolutions up to 4096 texels. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 004";
            clause = "TEM-008-02";
            normType = "shall";
        }
    }

    requirement def <'TEM-008-03'> EnvironmentPassReq {
        doc /* The sky and atmosphere pass shall render directional sun discs, cloud cover, panorama reflections, and exponential distance haze. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 004";
            clause = "TEM-008-03";
            normType = "shall";
        }
    }

    requirement def <'TEM-008-04'> WaterRainReq {
        doc /* The weather surface pass shall shade multiscale water waves, shore-depth contact fades, wet surfaces, and 128x128 rain-catchment puddles. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 004";
            clause = "TEM-008-04";
            normType = "shall";
        }
    }

    requirement def <'TEM-009'> PluggableCpuAndAcceleratorTileBackends {
        doc /* The execution backend shall dispatch tile workloads across deterministic SIMD workers or portable GPU queues with automatic fallback and RAII cleanup. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 005";
            clause = "TEM-009";
            normType = "shall";
        }
        requirement <'TEM-009-01'> tileExecutor : TileExecutorReq;
        requirement <'TEM-009-02'> cpuTileBackend : CpuTileBackendReq;
        requirement <'TEM-009-03'> openClTileBackend : OpenClTileBackendReq;
        requirement <'TEM-009-04'> openClTileKernels : OpenClTileKernelsReq;
    }

    requirement def <'TEM-009-01'> TileExecutorReq {
        doc /* The tile scheduler shall partition dirty 64x64 tiles across at most 16 worker queues without shared-tile write races. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 005";
            clause = "TEM-009-01";
            normType = "shall";
        }
    }

    requirement def <'TEM-009-02'> CpuTileBackendReq {
        doc /* The SIMD tile backend shall execute 4-wide packed pixel shading on x86_64 hosts with an identical scalar fallback. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 005";
            clause = "TEM-009-02";
            normType = "shall";
        }
    }

    requirement def <'TEM-009-03'> OpenClTileBackendReq {
        doc /* The accelerator tile backend shall fall back cleanly to SIMD execution on device failure and release every handle on teardown. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 005";
            clause = "TEM-009-03";
            normType = "shall";
        }
    }

    requirement def <'TEM-009-04'> OpenClTileKernelsReq {
        doc /* Portable C99 accelerator tile kernels shall match reference colour outputs within one 8-bit step and preserve exact picking identifiers. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 005";
            clause = "TEM-009-04";
            normType = "shall";
        }
    }

    requirement def <'TEM-010'> ConsumerFacadesDiagnosticsAndAssurance {
        doc /* The integration subsystem shall expose zero-copy display-compositor and simulation-engine facades with accessible diagnostics and zero core-system back-dependencies. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 006";
            clause = "TEM-010";
            normType = "shall";
        }
        requirement <'TEM-010-01'> dreadnoughtBridge : DreadnoughtBridgeReq;
        requirement <'TEM-010-02'> orionFacade : OrionFacadeReq;
        requirement <'TEM-010-03'> diagnostics : DiagnosticsReq;
        requirement <'TEM-010-04'> libraryBuild : LibraryBuildReq;
    }

    requirement def <'TEM-010-01'> DreadnoughtBridgeReq {
        doc /* The display-compositor bridge shall package segmented surface descriptors, colour-space tags, and coalesced 64x64 damage rectangles into one atomic frame commit. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 006";
            clause = "TEM-010-01";
            normType = "shall";
        }
    }

    requirement def <'TEM-010-02'> OrionFacadeReq {
        doc /* The simulation-renderer facade shall implement offscreen multisample rendering, entity picking, pixel readback, and linear surface scaling without external graphics headers. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 006";
            clause = "TEM-010-02";
            normType = "shall";
        }
    }

    requirement def <'TEM-010-03'> DiagnosticsReq {
        doc /* The diagnostics reporter shall emit plain-text backend, tile-damage, and frame-time summaries while supporting high-contrast zero-motion wireframe inspection. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 006";
            clause = "TEM-010-03";
            normType = "shall";
        }
    }

    requirement def <'TEM-010-04'> LibraryBuildReq {
        doc /* The library build shall compile under strict C++23 warnings within 64 MB test memory and pass sanitiser, fuzzer, and proof gates. */
        @NormativeRef {
            'standard' = "VictoriOS Temeraire Implementation Plan";
            volume = "Phase 006";
            clause = "TEM-010-04";
            normType = "shall";
        }
    }
}
