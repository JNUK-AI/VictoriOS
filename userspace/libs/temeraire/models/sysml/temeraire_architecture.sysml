package TemeraireBlocks {
    doc /* Sovereign hosted C++23 2D and 3D vector graphics library architecture under userspace/libs/temeraire/. */

    port def SurfaceSegmentPort {
        doc /* Non-owning segmented pixel surface view port for up to 16 regions of 4194304 B. */
    }

    port def SceneFramePort {
        doc /* Immutable draw, light, probe, and camera submission port for offscreen rendering. */
    }

    port def TileDispatchPort {
        doc /* Disjoint 64x64 dirty-tile workload dispatch port feeding CPU SIMD or OpenCL backends. */
    }

    part def FoundationAndTargetPart {
        doc /* R1 finite mathematics, bounds checking, linear colour conversion, multi-region targets, and 64x64 damage tracking. */
        port surfaceOut : SurfaceSegmentPort;
    }

    part def Vector2DEnginePart {
        doc /* R2 bounded curve flattening, stroke expansion, glyph shaping and triangulation, command stack, brushes, and winding rasteriser. */
    }

    part def Raster3DPipelinePart {
        doc /* R3 immutable mesh validation, 6-plane frustum clipping, tile binning, multisample rasterisation, picking, and translucency. */
        port frameIn : SceneFramePort;
    }

    part def ShadingAndLightingPart {
        doc /* R4 typed PBR material library, shadows, half-resolution ambient occlusion, interior probes, light baking, sky, water, and rain. */
    }

    part def ExecutionBackendPart {
        doc /* R5 disjoint worker scheduler, 4-wide SIMD CPU backend, dynamic OpenCL fallback backend, and portable C99 tile kernels. */
        port tiles : TileDispatchPort;
    }

    part def ConsumerFacadePart {
        doc /* R6 Dreadnought atomic frame commit bridge, Orion offscreen renderer facade, and accessible diagnostics reporter. */
        port surfaceOut : SurfaceSegmentPort;
        port frameIn : SceneFramePort;
    }

    action def RenderTileFrameAction {
        doc /* Validate scene or vector inputs, bin dirty 64x64 tiles, dispatch disjoint workers, and emit atomic surface commits. */
    }

    part def TemeraireLibrary {
        doc /* Top-level sovereign 2D and 3D vector graphics library component with zero core OS back-dependencies. */
        part foundation : FoundationAndTargetPart;
        part vector2d : Vector2DEnginePart;
        part raster3d : Raster3DPipelinePart;
        part shading : ShadingAndLightingPart;
        part backend : ExecutionBackendPart;
        part facade : ConsumerFacadePart;
        action renderFrame : RenderTileFrameAction;
    }
}
