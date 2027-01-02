package TemeraireVerification {
    doc /* Formal proofs and host GTest verification bindings for userspace/libs/temeraire/. */
    private import VictoriosNormativeRef::*;
    private import TemeraireRequirements::*;

    verification def VerifyTem001 {
        doc /* Parent trace for TEM-001 foundation maths, bounds validation, and linear colour codec. */
        @VerificationTrace {
            requirementId = "TEM-001";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/Math.hpp, userspace/libs/temeraire/include/temeraire/Bounds.hpp, userspace/libs/temeraire/include/temeraire/Colour.hpp, userspace/libs/temeraire/src/ColourLut.cpp";
            smtProof = "userspace/libs/temeraire/verification/smt/foundation_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/foundation_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : FoundationMathsAndColour;
        }
    }

    verification def VerifyTem00101 {
        doc /* Verify vector, matrix, and reversed-Z perspective transforms. */
        @VerificationTrace {
            requirementId = "TEM-001-01";
            parentRequirementId = "TEM-001";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/Math.hpp";
            smtProof = "userspace/libs/temeraire/verification/smt/foundation_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/foundation_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : MathTransformsReq;
        }
    }

    verification def VerifyTem00102 {
        doc /* Verify non-finite coordinates, degenerate camera axes, and viewport rejection. */
        @VerificationTrace {
            requirementId = "TEM-001-02";
            parentRequirementId = "TEM-001";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/Bounds.hpp";
            smtProof = "";
            bmcProof = "userspace/libs/temeraire/verification/bmc/foundation_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : BoundsValidationReq;
        }
    }

    verification def VerifyTem00103 {
        doc /* Verify linear-light pixel decoding and premultiplied alpha blending. */
        @VerificationTrace {
            requirementId = "TEM-001-03";
            parentRequirementId = "TEM-001";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/Colour.hpp";
            smtProof = "userspace/libs/temeraire/verification/smt/foundation_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/foundation_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : ColourCodecReq;
        }
    }

    verification def VerifyTem00104 {
        doc /* Verify monotonic clamping transfer LUT encoding across pixel formats. */
        @VerificationTrace {
            requirementId = "TEM-001-04";
            parentRequirementId = "TEM-001";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/src/ColourLut.cpp";
            smtProof = "userspace/libs/temeraire/verification/smt/foundation_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/foundation_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : ColourLutReq;
        }
    }

    verification def VerifyTem002 {
        doc /* Parent trace for TEM-002 segmented surfaces, render targets, damage tracking, and blitting. */
        @VerificationTrace {
            requirementId = "TEM-002";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/MultiRegionSurface.hpp, userspace/libs/temeraire/include/temeraire/RenderTarget.hpp, userspace/libs/temeraire/include/temeraire/DamageTracker.hpp, userspace/libs/temeraire/src/TargetBlit.cpp";
            smtProof = "userspace/libs/temeraire/verification/smt/foundation_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/foundation_bmc.cpp";
            tlaModel = "userspace/libs/temeraire/verification/tla/RenderTargetLifecycle.tla";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : MultiRegionTargetsAndDamage;
        }
    }

    verification def VerifyTem00201 {
        doc /* Verify multi-region 3840x2160 surface addressing across up to 16 segments. */
        @VerificationTrace {
            requirementId = "TEM-002-01";
            parentRequirementId = "TEM-002";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/MultiRegionSurface.hpp";
            smtProof = "userspace/libs/temeraire/verification/smt/foundation_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/foundation_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : MultiRegionSurfaceReq;
        }
    }

    verification def VerifyTem00202 {
        doc /* Verify colour, entity ID, and depth attachments across 1, 2, 4, or 8 samples. */
        @VerificationTrace {
            requirementId = "TEM-002-02";
            parentRequirementId = "TEM-002";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/RenderTarget.hpp";
            smtProof = "";
            bmcProof = "userspace/libs/temeraire/verification/bmc/foundation_bmc.cpp";
            tlaModel = "userspace/libs/temeraire/verification/tla/RenderTargetLifecycle.tla";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : RenderTargetReq;
        }
    }

    verification def VerifyTem00203 {
        doc /* Verify 64x64 dirty-tile coalescing into at most 32 damage rectangles. */
        @VerificationTrace {
            requirementId = "TEM-002-03";
            parentRequirementId = "TEM-002";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/DamageTracker.hpp";
            smtProof = "userspace/libs/temeraire/verification/smt/foundation_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/foundation_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : DamageTrackerReq;
        }
    }

    verification def VerifyTem00204 {
        doc /* Verify pixel readback and linear scaled surface blitting. */
        @VerificationTrace {
            requirementId = "TEM-002-04";
            parentRequirementId = "TEM-002";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/src/TargetBlit.cpp";
            smtProof = "";
            bmcProof = "userspace/libs/temeraire/verification/bmc/foundation_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : TargetBlitReq;
        }
    }

    verification def VerifyTem00205 {
        doc /* Verify 64-bit half-float surface reads and writes across 8-byte-aligned segments. */
        @VerificationTrace {
            requirementId = "TEM-002-05";
            parentRequirementId = "TEM-002";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/MultiRegionSurface.hpp";
            smtProof = "userspace/libs/temeraire/verification/smt/foundation_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/foundation_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : HalfFloatSurfaceAccessReq;
        }
    }

    verification def VerifyTem003 {
        doc /* Parent trace for TEM-003 bounded vector paths, strokes, glyphs, and triangulation. */
        @VerificationTrace {
            requirementId = "TEM-003";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/Path2D.hpp, userspace/libs/temeraire/src/Stroke2D.cpp, userspace/libs/temeraire/include/temeraire/Glyph2D.hpp, userspace/libs/temeraire/src/GlyphTriangulator.cpp";
            smtProof = "userspace/libs/temeraire/verification/smt/vector2d_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/vector2d_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : VectorPathsStrokesAndGlyphs;
        }
    }

    verification def VerifyTem00301 {
        doc /* Verify bounded curve flattening within 64 segments per curve. */
        @VerificationTrace {
            requirementId = "TEM-003-01";
            parentRequirementId = "TEM-003";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/Path2D.hpp";
            smtProof = "userspace/libs/temeraire/verification/smt/vector2d_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/vector2d_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : PathFlattenReq;
        }
    }

    verification def VerifyTem00302 {
        doc /* Verify stroke expansion for caps, joins, and mitre-limit bevel fallback. */
        @VerificationTrace {
            requirementId = "TEM-003-02";
            parentRequirementId = "TEM-003";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/src/Stroke2D.cpp";
            smtProof = "userspace/libs/temeraire/verification/smt/vector2d_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/vector2d_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : StrokeExpandReq;
        }
    }

    verification def VerifyTem00303 {
        doc /* Verify multi-contour glyph validation and positioned text run layout. */
        @VerificationTrace {
            requirementId = "TEM-003-03";
            parentRequirementId = "TEM-003";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/Glyph2D.hpp";
            smtProof = "";
            bmcProof = "userspace/libs/temeraire/verification/bmc/vector2d_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : GlyphShapeReq;
        }
    }

    verification def VerifyTem00304 {
        doc /* Verify planar triangulation of closed vector glyph contours. */
        @VerificationTrace {
            requirementId = "TEM-003-04";
            parentRequirementId = "TEM-003";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/src/GlyphTriangulator.cpp";
            smtProof = "userspace/libs/temeraire/verification/smt/vector2d_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/vector2d_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : GlyphTriangulateReq;
        }
    }

    verification def VerifyTem004 {
        doc /* Parent trace for TEM-004 command stack, brushes, winding rasteriser, and tile compositor. */
        @VerificationTrace {
            requirementId = "TEM-004";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/CommandList2D.hpp, userspace/libs/temeraire/include/temeraire/Brush2D.hpp, userspace/libs/temeraire/src/WindingRaster2D.cpp, userspace/libs/temeraire/src/TileCompositor2D.cpp";
            smtProof = "userspace/libs/temeraire/verification/smt/vector2d_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/vector2d_bmc.cpp";
            tlaModel = "userspace/libs/temeraire/verification/tla/CommandStack2D.tla";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : TileVectorRasterAndBrushes;
        }
    }

    verification def VerifyTem00401 {
        doc /* Verify bounded 32-level affine transform and scissor stack. */
        @VerificationTrace {
            requirementId = "TEM-004-01";
            parentRequirementId = "TEM-004";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/CommandList2D.hpp";
            smtProof = "";
            bmcProof = "userspace/libs/temeraire/verification/bmc/vector2d_bmc.cpp";
            tlaModel = "userspace/libs/temeraire/verification/tla/CommandStack2D.tla";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : CommandListReq;
        }
    }

    verification def VerifyTem00402 {
        doc /* Verify linear-light solid, linear-gradient, and radial-gradient brushes. */
        @VerificationTrace {
            requirementId = "TEM-004-02";
            parentRequirementId = "TEM-004";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/Brush2D.hpp";
            smtProof = "userspace/libs/temeraire/verification/smt/vector2d_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/vector2d_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : BrushEvalReq;
        }
    }

    verification def VerifyTem00403 {
        doc /* Verify analytic coverage under non-zero and even-odd winding rules. */
        @VerificationTrace {
            requirementId = "TEM-004-03";
            parentRequirementId = "TEM-004";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/src/WindingRaster2D.cpp";
            smtProof = "userspace/libs/temeraire/verification/smt/vector2d_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/vector2d_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : WindingRasterReq;
        }
    }

    verification def VerifyTem00404 {
        doc /* Verify clean-tile skipping and 16.6 ms 1920x1080 tile compositing. */
        @VerificationTrace {
            requirementId = "TEM-004-04";
            parentRequirementId = "TEM-004";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/src/TileCompositor2D.cpp";
            smtProof = "";
            bmcProof = "userspace/libs/temeraire/verification/bmc/vector2d_bmc.cpp";
            tlaModel = "userspace/libs/temeraire/verification/tla/CommandStack2D.tla";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : TileCompositorReq;
        }
    }

    verification def VerifyTem005 {
        doc /* Parent trace for TEM-005 3D meshes, frustum clipper, tile binner, and rasteriser. */
        @VerificationTrace {
            requirementId = "TEM-005";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/Mesh3D.hpp, userspace/libs/temeraire/src/Clipper3D.cpp, userspace/libs/temeraire/src/TileBinner3D.cpp, userspace/libs/temeraire/src/Raster3D.cpp";
            smtProof = "userspace/libs/temeraire/verification/smt/raster3d_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/raster3d_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : MeshClippingBinningAndRaster;
        }
    }

    verification def VerifyTem00501 {
        doc /* Verify immutable mesh validation and singular normal-transform rejection. */
        @VerificationTrace {
            requirementId = "TEM-005-01";
            parentRequirementId = "TEM-005";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/Mesh3D.hpp";
            smtProof = "";
            bmcProof = "userspace/libs/temeraire/verification/bmc/raster3d_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : MeshContainerReq;
        }
    }

    verification def VerifyTem00502 {
        doc /* Verify six-plane homogeneous clipping bounded to eight output triangles. */
        @VerificationTrace {
            requirementId = "TEM-005-02";
            parentRequirementId = "TEM-005";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/src/Clipper3D.cpp";
            smtProof = "userspace/libs/temeraire/verification/smt/raster3d_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/raster3d_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : Clipper3DReq;
        }
    }

    verification def VerifyTem00503 {
        doc /* Verify deterministic 64x64 coarse and 16x16 fine tile binning. */
        @VerificationTrace {
            requirementId = "TEM-005-03";
            parentRequirementId = "TEM-005";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/src/TileBinner3D.cpp";
            smtProof = "userspace/libs/temeraire/verification/smt/raster3d_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/raster3d_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : TileBinner3DReq;
        }
    }

    verification def VerifyTem00504 {
        doc /* Verify top-left edge rules, perspective interpolation, and reversed-depth MSAA rasterisation. */
        @VerificationTrace {
            requirementId = "TEM-005-04";
            parentRequirementId = "TEM-005";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/src/Raster3D.cpp";
            smtProof = "userspace/libs/temeraire/verification/smt/raster3d_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/raster3d_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : Raster3DReq;
        }
    }

    verification def VerifyTem006 {
        doc /* Parent trace for TEM-006 picking, translucency, editor overlays, and inspection pass. */
        @VerificationTrace {
            requirementId = "TEM-006";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/Picking3D.hpp, userspace/libs/temeraire/src/Translucency3D.cpp, userspace/libs/temeraire/src/EditorOverlay3D.cpp, userspace/libs/temeraire/src/InspectionPass3D.cpp";
            smtProof = "userspace/libs/temeraire/verification/smt/raster3d_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/raster3d_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : PickingOverlaysAndTranslucency;
        }
    }

    verification def VerifyTem00601 {
        doc /* Verify nearest covered non-zero-opacity sample picking ID resolution. */
        @VerificationTrace {
            requirementId = "TEM-006-01";
            parentRequirementId = "TEM-006";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/Picking3D.hpp";
            smtProof = "userspace/libs/temeraire/verification/smt/raster3d_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/raster3d_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : Picking3DReq;
        }
    }

    verification def VerifyTem00602 {
        doc /* Verify bounded intersecting translucent triangle splitting and back-to-front sorting. */
        @VerificationTrace {
            requirementId = "TEM-006-02";
            parentRequirementId = "TEM-006";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/src/Translucency3D.cpp";
            smtProof = "userspace/libs/temeraire/verification/smt/raster3d_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/raster3d_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : Translucency3DReq;
        }
    }

    verification def VerifyTem00603 {
        doc /* Verify ground grid and selection outline rendering without writing picking IDs. */
        @VerificationTrace {
            requirementId = "TEM-006-03";
            parentRequirementId = "TEM-006";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/src/EditorOverlay3D.cpp";
            smtProof = "";
            bmcProof = "userspace/libs/temeraire/verification/bmc/raster3d_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : EditorOverlayReq;
        }
    }

    verification def VerifyTem00604 {
        doc /* Verify isolated depth composition for through-scene inspection geometry. */
        @VerificationTrace {
            requirementId = "TEM-006-04";
            parentRequirementId = "TEM-006";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/src/InspectionPass3D.cpp";
            smtProof = "";
            bmcProof = "userspace/libs/temeraire/verification/bmc/raster3d_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : InspectionPassReq;
        }
    }

    verification def VerifyTem007 {
        doc /* Parent trace for TEM-007 material library, surface shading, shadows, and ambient occlusion. */
        @VerificationTrace {
            requirementId = "TEM-007";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/MaterialLibrary.hpp, userspace/libs/temeraire/src/MaterialShading.cpp, userspace/libs/temeraire/src/ShadowPass.cpp, userspace/libs/temeraire/src/SsaoPass.cpp";
            smtProof = "userspace/libs/temeraire/verification/smt/shading_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/shading_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : TypedMaterialsShadowsAndOcclusion;
        }
    }

    verification def VerifyTem00701 {
        doc /* Verify square repeating detail-layer validation and wrapping channel sampling. */
        @VerificationTrace {
            requirementId = "TEM-007-01";
            parentRequirementId = "TEM-007";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/MaterialLibrary.hpp";
            smtProof = "";
            bmcProof = "userspace/libs/temeraire/verification/bmc/shading_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : MaterialLibraryReq;
        }
    }

    verification def VerifyTem00702 {
        doc /* Verify microfacet reflectance, unlit blend, retroreflection, switched lamps, and masked foliage. */
        @VerificationTrace {
            requirementId = "TEM-007-02";
            parentRequirementId = "TEM-007";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/src/MaterialShading.cpp";
            smtProof = "userspace/libs/temeraire/verification/smt/shading_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/shading_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : MaterialShadingReq;
        }
    }

    verification def VerifyTem00703 {
        doc /* Verify texel-stabilised sun shadows, eight point-light maps, and downlight lookups. */
        @VerificationTrace {
            requirementId = "TEM-007-03";
            parentRequirementId = "TEM-007";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/src/ShadowPass.cpp";
            smtProof = "userspace/libs/temeraire/verification/smt/shading_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/shading_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : ShadowPassReq;
        }
    }

    verification def VerifyTem00704 {
        doc /* Verify half-resolution ambient visibility and short-range bounced colour estimation. */
        @VerificationTrace {
            requirementId = "TEM-007-04";
            parentRequirementId = "TEM-007";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/src/SsaoPass.cpp";
            smtProof = "";
            bmcProof = "userspace/libs/temeraire/verification/bmc/shading_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : SsaoPassReq;
        }
    }

    verification def VerifyTem008 {
        doc /* Parent trace for TEM-008 interior probes, light baking, sky haze, and water/rain shading. */
        @VerificationTrace {
            requirementId = "TEM-008";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/InteriorProbe.hpp, userspace/libs/temeraire/src/LightBake.cpp, userspace/libs/temeraire/src/EnvironmentPass.cpp, userspace/libs/temeraire/src/WaterRainShading.cpp";
            smtProof = "userspace/libs/temeraire/verification/smt/shading_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/shading_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : InteriorProbesSkyAndWeather;
        }
    }

    verification def VerifyTem00801 {
        doc /* Verify up to eight six-face interior probes with apertures and vertical gap blending. */
        @VerificationTrace {
            requirementId = "TEM-008-01";
            parentRequirementId = "TEM-008";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/InteriorProbe.hpp";
            smtProof = "userspace/libs/temeraire/verification/smt/shading_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/shading_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : InteriorProbeReq;
        }
    }

    verification def VerifyTem00802 {
        doc /* Verify crossed-string diffuse form-factor room lightmap baking. */
        @VerificationTrace {
            requirementId = "TEM-008-02";
            parentRequirementId = "TEM-008";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/src/LightBake.cpp";
            smtProof = "userspace/libs/temeraire/verification/smt/shading_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/shading_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : LightBakeReq;
        }
    }

    verification def VerifyTem00803 {
        doc /* Verify directional sun disc, cloud cover, panorama reflections, and exponential haze. */
        @VerificationTrace {
            requirementId = "TEM-008-03";
            parentRequirementId = "TEM-008";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/src/EnvironmentPass.cpp";
            smtProof = "";
            bmcProof = "userspace/libs/temeraire/verification/bmc/shading_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : EnvironmentPassReq;
        }
    }

    verification def VerifyTem00804 {
        doc /* Verify multiscale water waves, shore fade, wet response, and 128x128 rain puddles. */
        @VerificationTrace {
            requirementId = "TEM-008-04";
            parentRequirementId = "TEM-008";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/src/WaterRainShading.cpp";
            smtProof = "userspace/libs/temeraire/verification/smt/shading_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/shading_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : WaterRainReq;
        }
    }

    verification def VerifyTem009 {
        doc /* Parent trace for TEM-009 tile scheduler, SIMD CPU backend, OpenCL fallback, and C99 kernels. */
        @VerificationTrace {
            requirementId = "TEM-009";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/TileExecutor.hpp, userspace/libs/temeraire/src/CpuTileBackend.cpp, userspace/libs/temeraire/src/OpenClTileBackend.cpp, userspace/libs/temeraire/kernels/generic/TemeraireTiles.cl";
            smtProof = "userspace/libs/temeraire/verification/smt/tile_backend_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/tile_backend_bmc.cpp";
            tlaModel = "userspace/libs/temeraire/verification/tla/TileBackendLifecycle.tla";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : PluggableCpuAndAcceleratorTileBackends;
        }
    }

    verification def VerifyTem00901 {
        doc /* Verify disjoint dirty-tile partitioning across up to 16 worker queues. */
        @VerificationTrace {
            requirementId = "TEM-009-01";
            parentRequirementId = "TEM-009";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/TileExecutor.hpp";
            smtProof = "userspace/libs/temeraire/verification/smt/tile_backend_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/tile_backend_bmc.cpp";
            tlaModel = "userspace/libs/temeraire/verification/tla/TileBackendLifecycle.tla";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : TileExecutorReq;
        }
    }

    verification def VerifyTem00902 {
        doc /* Verify 4-wide SIMD pixel shading and identical scalar fallback parity. */
        @VerificationTrace {
            requirementId = "TEM-009-02";
            parentRequirementId = "TEM-009";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/src/CpuTileBackend.cpp";
            smtProof = "userspace/libs/temeraire/verification/smt/tile_backend_proof.py";
            bmcProof = "userspace/libs/temeraire/verification/bmc/tile_backend_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : CpuTileBackendReq;
        }
    }

    verification def VerifyTem00903 {
        doc /* Verify OpenCL failure fallback to SIMD CPU backend and full handle release. */
        @VerificationTrace {
            requirementId = "TEM-009-03";
            parentRequirementId = "TEM-009";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/src/OpenClTileBackend.cpp";
            smtProof = "userspace/libs/temeraire/verification/smt/tile_backend_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/temeraire/verification/tla/TileBackendLifecycle.tla";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : OpenClTileBackendReq;
        }
    }

    verification def VerifyTem00904 {
        doc /* Verify portable C99 OpenCL tile kernels match reference colour and picking IDs. */
        @VerificationTrace {
            requirementId = "TEM-009-04";
            parentRequirementId = "TEM-009";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/kernels/generic/TemeraireTiles.cl";
            smtProof = "userspace/libs/temeraire/verification/smt/tile_backend_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : OpenClTileKernelsReq;
        }
    }

    verification def VerifyTem010 {
        doc /* Parent trace for TEM-010 consumer facades, diagnostics, and library build assurance. */
        @VerificationTrace {
            requirementId = "TEM-010";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/DreadnoughtBridge.hpp, userspace/libs/temeraire/include/temeraire/OrionFacade.hpp, userspace/libs/temeraire/include/temeraire/Diagnostics.hpp, userspace/libs/temeraire/CMakeLists.txt";
            smtProof = "";
            bmcProof = "userspace/libs/temeraire/verification/bmc/facade_bmc.cpp";
            tlaModel = "userspace/libs/temeraire/verification/tla/AtomicFrameCommit.tla";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : ConsumerFacadesDiagnosticsAndAssurance;
        }
    }

    verification def VerifyTem01001 {
        doc /* Verify Dreadnought atomic multi-region frame commit packaging. */
        @VerificationTrace {
            requirementId = "TEM-010-01";
            parentRequirementId = "TEM-010";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/DreadnoughtBridge.hpp";
            smtProof = "";
            bmcProof = "userspace/libs/temeraire/verification/bmc/facade_bmc.cpp";
            tlaModel = "userspace/libs/temeraire/verification/tla/AtomicFrameCommit.tla";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : DreadnoughtBridgeReq;
        }
    }

    verification def VerifyTem01002 {
        doc /* Verify header-clean Orion offscreen renderer facade contract. */
        @VerificationTrace {
            requirementId = "TEM-010-02";
            parentRequirementId = "TEM-010";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/OrionFacade.hpp";
            smtProof = "";
            bmcProof = "userspace/libs/temeraire/verification/bmc/facade_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : OrionFacadeReq;
        }
    }

    verification def VerifyTem01003 {
        doc /* Verify plain-text diagnostics formatting and high-contrast zero-motion wireframe mode. */
        @VerificationTrace {
            requirementId = "TEM-010-03";
            parentRequirementId = "TEM-010";
            subsystem = "temeraire";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/include/temeraire/Diagnostics.hpp";
            smtProof = "";
            bmcProof = "userspace/libs/temeraire/verification/bmc/facade_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : DiagnosticsReq;
        }
    }

    verification def VerifyTem01004 {
        doc /* Verify strict C++23 library build flags and 64 MB host test memory limit. */
        @VerificationTrace {
            requirementId = "TEM-010-04";
            parentRequirementId = "TEM-010";
            subsystem = "temeraire";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/libs/temeraire/CMakeLists.txt";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/temeraire/tests/TemeraireTest.cpp";
        }
        objective {
            verify requirement req : LibraryBuildReq;
        }
    }
}
