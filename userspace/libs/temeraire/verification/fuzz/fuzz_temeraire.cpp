#include "../../src/Clipper3D.cpp"
#include "../../src/ColourLut.cpp"
#include "../../src/CpuTileBackend.cpp"
#include "../../src/EditorOverlay3D.cpp"
#include "../../src/EnvironmentPass.cpp"
#include "../../src/GlyphTriangulator.cpp"
#include "../../src/InspectionPass3D.cpp"
#include "../../src/LightBake.cpp"
#include "../../src/MaterialShading.cpp"
#include "../../src/Raster3D.cpp"
#include "../../src/ShadowPass.cpp"
#include "../../src/SsaoPass.cpp"
#include "../../src/Stroke2D.cpp"
#include "../../src/TargetBlit.cpp"
#include "../../src/TileBinner3D.cpp"
#include "../../src/TileCompositor2D.cpp"
#include "../../src/Translucency3D.cpp"
#include "../../src/WaterRainShading.cpp"
#include "../../src/WindingRaster2D.cpp"

#include "temeraire/Bounds.hpp"
#include "temeraire/Brush2D.hpp"
#include "temeraire/Colour.hpp"
#include "temeraire/CommandList2D.hpp"
#include "temeraire/DamageTracker.hpp"
#include "temeraire/Diagnostics.hpp"
#include "temeraire/DreadnoughtBridge.hpp"
#include "temeraire/Glyph2D.hpp"
#include "temeraire/InteriorProbe.hpp"
#include "temeraire/MaterialLibrary.hpp"
#include "temeraire/Math.hpp"
#include "temeraire/Mesh3D.hpp"
#include "temeraire/MultiRegionSurface.hpp"
#include "temeraire/OrionFacade.hpp"
#include "temeraire/Path2D.hpp"
#include "temeraire/Picking3D.hpp"
#include "temeraire/RenderTarget.hpp"
#include "temeraire/TileExecutor.hpp"

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

/// @brief Bounded libFuzzer harness exercising Temeraire bounds, colour, paths, clipping, and diagnostics.
/// @param data Input fuzz byte slice.
/// @param size Byte count in `data`.
/// @return Always zero per libFuzzer contract.
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    if ((data == nullptr) || (size < 8U)) {
        return 0;
    }
    const uint32_t packed { static_cast<uint32_t>(data[0]) | (static_cast<uint32_t>(data[1]) << 8U)
        | (static_cast<uint32_t>(data[2]) << 16U) | (static_cast<uint32_t>(data[3]) << 24U) };
    const temeraire::LinearRgba lin { temeraire::decodePixelToLinear(packed, temeraire::PixelFormat::Rgba8Srgb) };
    const uint8_t srgb { temeraire::encodeLinearChannelToSrgb8(lin.r) };
    if (static_cast<uint32_t>(srgb) > 255U) {
        abort();
    }

    const int32_t w { static_cast<int32_t>(data[4]) - 16 };
    const int32_t h { static_cast<int32_t>(data[5]) - 16 };
    temeraire::ViewportBounds vp {};
    const temeraire::Status vst { temeraire::validateViewport(w, h, &vp) };
    if ((vst == temeraire::Status::Ok) && ((vp.width == 0U) || (vp.width > temeraire::kMaxCanvasWidth))) {
        abort();
    }

    temeraire::DamageTracker dmg {};
    if (dmg.reset(640U, 360U) == temeraire::Status::Ok) {
        dmg.markRectDirty(static_cast<int32_t>(data[6]) * 4, static_cast<int32_t>(data[7]) * 2, 128, 128);
        const temeraire::DamageBatch batch { dmg.coalesce() };
        if (batch.count > temeraire::kMaxDamageRects) {
            abort();
        }
        temeraire::TilePartition part {};
        if (temeraire::partitionDirtyTiles(dmg, static_cast<size_t>(data[0] % 24U), part) == temeraire::Status::Ok) {
            if (!temeraire::verifyPartitionDisjoint(part)) {
                abort();
            }
        }
    }

    temeraire::Path2D path {};
    if (path.moveTo(static_cast<float>(data[0]), static_cast<float>(data[1])) == temeraire::Status::Ok) {
        const temeraire::Vec2 c1 { static_cast<float>(data[2]), static_cast<float>(data[3]) };
        const temeraire::Vec2 c2 { static_cast<float>(data[4]), static_cast<float>(data[5]) };
        const temeraire::Vec2 end { static_cast<float>(data[6]), static_cast<float>(data[7]) };
        if ((path.cubicTo(c1, c2, end, 0.25F) == temeraire::Status::Ok)
            && (path.edgeCount() > temeraire::kMaxCurveSegments)) {
            abort();
        }
    }

    temeraire::FrameDiagnostics diag {};
    diag.dirtyTiles = data[0];
    diag.totalTiles = 60U;
    diag.frameMs    = static_cast<float>(data[1]) * 0.1F;
    char buf[128] {};
    if (temeraire::formatDiagnosticsText(diag, buf, sizeof(buf)) >= sizeof(buf)) {
        abort();
    }
    return 0;
}
