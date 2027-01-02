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

#include "MockOpenClRuntime.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <dlfcn.h>
#include <fstream>
#include <gtest/gtest.h>
#include <limits>
#include <string>
#include <sys/resource.h>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

struct OwnedTarget {
    std::vector<temeraire::LinearRgba> msaaCol;
    std::vector<uint32_t> msaaId;
    std::vector<float> msaaDepth;
    std::vector<temeraire::LinearRgba> resCol;
    std::vector<uint32_t> resId;
    temeraire::RenderTarget target;

    bool init(uint32_t w, uint32_t h, uint32_t samples)
    {
        const size_t pixels = static_cast<size_t>(w) * static_cast<size_t>(h);
        const size_t total  = pixels * static_cast<size_t>(samples);
        msaaCol.assign(total, temeraire::LinearRgba {});
        msaaId.assign(total, 0U);
        msaaDepth.assign(total, 0.0F);
        resCol.assign(pixels, temeraire::LinearRgba {});
        resId.assign(pixels, 0U);
        const temeraire::AttachmentArena arena {
            msaaCol.data(),
            msaaId.data(),
            msaaDepth.data(),
            resCol.data(),
            resId.data(),
            total,
            pixels,
        };
        return target.bind(temeraire::ViewportBounds { w, h }, samples, arena) == temeraire::Status::Ok;
    }
};

TEST(TemeraireR1, MathTransformsAndReversedZ)
{
    temeraire::Transform3D xf {};
    xf.position                 = { 3.0F, -2.0F, 5.0F };
    xf.scale                    = { 2.0F, 2.0F, 2.0F };
    const temeraire::Mat4 model = xf.toMatrix();
    const temeraire::Vec3 out   = model.transformPoint({ 1.0F, 1.0F, 1.0F });
    EXPECT_NEAR(out.x, 5.0F, 1.0e-4F);
    EXPECT_NEAR(out.y, 0.0F, 1.0e-4F);
    EXPECT_NEAR(out.z, 7.0F, 1.0e-4F);
    EXPECT_TRUE(temeraire::isFiniteMat4(model));

    const temeraire::CameraView cam {};
    const temeraire::Mat4 view = cam.viewMatrix();
    const temeraire::Mat4 proj = cam.reversedZProjection(16.0F / 9.0F);
    EXPECT_TRUE(temeraire::isFiniteMat4(view));
    EXPECT_TRUE(temeraire::isFiniteMat4(proj));
    const temeraire::Vec4 nearClip = proj.multiply({ 0.0F, 0.0F, -cam.nearPlaneM, 1.0F });
    const temeraire::Vec4 farClip  = proj.multiply({ 0.0F, 0.0F, -cam.farPlaneM, 1.0F });
    EXPECT_NEAR(nearClip.z / nearClip.w, 1.0F, 1.0e-4F);
    EXPECT_NEAR(farClip.z / farClip.w, 0.0F, 1.0e-4F);
    EXPECT_EQ(temeraire::normaliseVec3({ 0.0F, 0.0F, 0.0F }).x, 0.0F);
}

TEST(TemeraireR1, BoundsRejectsInvalidAndDegenerateInputs)
{
    EXPECT_EQ(temeraire::validateViewport(0, 100), temeraire::Status::InvalidArgument);
    EXPECT_EQ(temeraire::validateViewport(100, -5), temeraire::Status::InvalidArgument);
    EXPECT_EQ(temeraire::validateViewport(3841, 100), temeraire::Status::OutOfBounds);
    EXPECT_EQ(temeraire::validateViewport(100, 2161), temeraire::Status::OutOfBounds);
    temeraire::ViewportBounds vp {};
    EXPECT_EQ(temeraire::validateViewport(1920, 1080, &vp), temeraire::Status::Ok);
    EXPECT_EQ(vp.width, 1920U);

    temeraire::CameraView bad {};
    bad.target = bad.eye;
    EXPECT_EQ(temeraire::validateCameraAxes(bad, 1.0F), temeraire::Status::InvalidArgument);
    bad.target = { 0.0F, 1.0F, 0.0F };
    bad.eye    = { 0.0F, 0.0F, 0.0F };
    bad.up     = { 0.0F, 1.0F, 0.0F };
    EXPECT_EQ(temeraire::validateCameraAxes(bad, 1.0F), temeraire::Status::InvalidArgument);
    bad.eye = { std::numeric_limits<float>::quiet_NaN(), 0.0F, 0.0F };
    EXPECT_EQ(temeraire::validateCameraAxes(bad, 1.0F), temeraire::Status::InvalidArgument);
    EXPECT_FALSE(temeraire::exactEqualFloat(std::numeric_limits<float>::quiet_NaN(), 0.0F));
}

TEST(TemeraireR1, ColourCodecAndMonotonicLut)
{
    uint8_t prev = 0U;
    for (int i = 0; i <= 1024; ++i) {
        const float lin   = static_cast<float>(i) / 1024.0F;
        const uint8_t enc = temeraire::encodeLinearChannelToSrgb8(lin);
        EXPECT_GE(enc, prev);
        prev = enc;
    }
    EXPECT_EQ(temeraire::encodeLinearChannelToSrgb8(std::numeric_limits<float>::quiet_NaN()), 0U);
    EXPECT_EQ(temeraire::encodeLinearChannelToSrgb8(5.0F), 255U);

    EXPECT_NEAR(temeraire::halfToFloat(0x3C00U), 1.0F, 1.0e-5F);
    EXPECT_NEAR(temeraire::halfToFloat(0x0001U), 5.9604645e-8F, 1.0e-9F);
    EXPECT_EQ(temeraire::halfToFloat(0x7C00U), 0.0F);
    const temeraire::LinearRgba halfCol
        = temeraire::decodePixelToLinear(0x3C003C00U, temeraire::PixelFormat::Rgba16Float, 0x3C003C00U);
    EXPECT_NEAR(halfCol.r, 1.0F, 1.0e-4F);

    const temeraire::LinearRgba lin10 { 0.5F, 0.25F, 0.75F, 1.0F };
    const uint32_t packed10           = temeraire::encodeLinearToRgb10A2(lin10);
    const temeraire::LinearRgba dec10 = temeraire::decodePixelToLinear(packed10, temeraire::PixelFormat::Rgb10A2Linear);
    EXPECT_NEAR(dec10.r, 0.5F, 2.0e-3F);
    EXPECT_NEAR(dec10.b, 0.75F, 2.0e-3F);
    const temeraire::LinearRgba blend
        = temeraire::blendLinearOver({ 0.5F, 0.0F, 0.0F, 0.5F }, { 0.0F, 1.0F, 0.0F, 1.0F });
    EXPECT_NEAR(blend.r, 0.5F, 1.0e-5F);
    EXPECT_NEAR(blend.g, 0.5F, 1.0e-5F);
}

TEST(TemeraireR1, MultiRegionSurfaceAndDamageTracker)
{
    std::vector<uint8_t> seg0(64U * 4U, 0U);
    std::vector<uint8_t> seg1(64U * 4U, 0U);
    temeraire::MultiRegionSurface surf {};
    surf.width        = 8U;
    surf.height       = 16U;
    surf.pitchBytes   = 32U;
    surf.format       = temeraire::PixelFormat::Rgbx32Srgb;
    surf.segmentCount = 2U;
    surf.segments[0]  = { seg0.data(), static_cast<uint32_t>(seg0.size()) };
    surf.segments[1]  = { seg1.data(), static_cast<uint32_t>(seg1.size()) };
    uint64_t total    = 0ULL;
    EXPECT_EQ(temeraire::validateSurfaceLayout(surf, &total), temeraire::Status::Ok);
    EXPECT_EQ(total, 512ULL);
    EXPECT_EQ(temeraire::writeSurfacePixelWord(surf, 3U, 12U, 0xFFAABBCCU), temeraire::Status::Ok);
    uint32_t got = 0U;
    EXPECT_EQ(temeraire::readSurfacePixelWord(surf, 3U, 12U, &got), temeraire::Status::Ok);
    EXPECT_EQ(got, 0xFFAABBCCU);
    EXPECT_EQ(temeraire::readSurfacePixelWord(surf, 8U, 0U, &got), temeraire::Status::OutOfBounds);

    temeraire::DamageTracker dmg {};
    EXPECT_EQ(dmg.reset(3840U, 2160U), temeraire::Status::Ok);
    for (uint32_t ty = 0U; ty < 34U; ++ty) {
        dmg.markTileDirty(ty % 60U, ty);
    }
    const temeraire::DamageBatch batch = dmg.coalesce();
    EXPECT_LE(batch.count, temeraire::kMaxDamageRects);
    EXPECT_EQ(batch.count, 1U);
    EXPECT_EQ(batch.rects[0].height, 2160U);

    OwnedTarget ot;
    ASSERT_TRUE(ot.init(64U, 64U, 4U));
    EXPECT_EQ(ot.target.setSamples(3U), temeraire::Status::InvalidArgument);
    EXPECT_EQ(ot.target.samples(), 4U);
    ot.target.clear({ 0.25F, 0.5F, 0.75F, 1.0F });
    const temeraire::Rgba8 px = temeraire::readResolvedPixel(ot.target, 10, 10);
    EXPECT_GT(px.b, px.g);
    EXPECT_EQ(temeraire::readResolvedPixel(ot.target, -1, 0).a, 0U);
}

TEST(TemeraireR2, PathsStrokesGlyphsAndTriangulation)
{
    temeraire::Path2D path {};
    EXPECT_EQ(path.moveTo(0.0F, 0.0F), temeraire::Status::Ok);
    EXPECT_EQ(path.quadTo({ 50.0F, 100.0F }, { 100.0F, 0.0F }, 0.01F), temeraire::Status::Ok);
    EXPECT_LE(path.edgeCount(), temeraire::kMaxCurveSegments);
    EXPECT_GT(path.edgeCount(), 4U);

    temeraire::Path2D line {};
    EXPECT_EQ(line.moveTo(10.0F, 10.0F), temeraire::Status::Ok);
    EXPECT_EQ(line.lineTo(50.0F, 10.0F), temeraire::Status::Ok);
    EXPECT_EQ(line.lineTo(12.0F, 12.0F), temeraire::Status::Ok);
    temeraire::StrokeStyle style {};
    style.width      = 4.0F;
    style.mitreLimit = 2.0F;
    style.join       = temeraire::LineJoin::Mitre;
    temeraire::Path2D stroked {};
    EXPECT_EQ(temeraire::expandStrokePath(line, style, stroked), temeraire::Status::Ok);
    EXPECT_GT(stroked.edgeCount(), 4U);

    temeraire::GlyphOutline badGlyph {};
    badGlyph.contourCount            = 1U;
    badGlyph.contours[0].count       = 1U;
    badGlyph.contours[0].points[0].x = std::numeric_limits<float>::infinity();
    EXPECT_EQ(temeraire::validateGlyphOutline(badGlyph), temeraire::Status::InvalidArgument);

    const temeraire::GlyphOutline gO = temeraire::makeBuiltinGlyph('O');
    temeraire::PlanarGlyphTriangle tris[32] {};
    size_t triCount = 0U;
    EXPECT_EQ(temeraire::triangulateGlyphContours(gO, tris, 32U, &triCount), temeraire::Status::Ok);
    EXPECT_EQ(triCount, 8U);
    float totalArea      = 0.0F;
    bool holeCentreHit   = false;
    const auto triArea2x = [](const temeraire::PlanarGlyphTriangle& t) {
        return std::fabs(((t.b.x - t.a.x) * (t.c.y - t.a.y)) - ((t.b.y - t.a.y) * (t.c.x - t.a.x)));
    };
    const auto insideTri = [](const temeraire::Vec2& p, const temeraire::PlanarGlyphTriangle& t) {
        const auto s = [](const temeraire::Vec2& u, const temeraire::Vec2& v, const temeraire::Vec2& w) {
            return ((v.x - u.x) * (w.y - u.y)) - ((v.y - u.y) * (w.x - u.x));
        };
        return (s(t.a, t.b, p) >= 0.0F) && (s(t.b, t.c, p) >= 0.0F) && (s(t.c, t.a, p) >= 0.0F);
    };
    for (size_t i = 0U; i < triCount; ++i) {
        totalArea += 0.5F * triArea2x(tris[i]);
        if (insideTri({ 33.0F, 50.0F }, tris[i])) {
            holeCentreHit = true;
        }
    }
    EXPECT_NEAR(totalArea, 4240.0F, 1.0F);
    EXPECT_FALSE(holeCentreHit);

    temeraire::GlyphOutline curved {};
    curved.contourCount          = 1U;
    curved.contours[0].count     = 3U;
    curved.contours[0].points[0] = { 0.0F, 0.0F, -1.0F, 0.0F };
    curved.contours[0].points[1] = { 25.0F, 60.0F, 50.0F, 0.0F };
    curved.contours[0].points[2] = { 50.0F, 0.0F, -1.0F, 0.0F };
    size_t curvedCount           = 0U;
    EXPECT_EQ(temeraire::triangulateGlyphContours(curved, tris, 32U, &curvedCount), temeraire::Status::Ok);
    EXPECT_GT(curvedCount, 1U);
    float maxCurvedY = 0.0F;
    for (size_t i = 0U; i < curvedCount; ++i) {
        maxCurvedY = std::max({ maxCurvedY, tris[i].a.y, tris[i].b.y, tris[i].c.y });
    }
    EXPECT_GT(maxCurvedY, 20.0F);
    temeraire::Path2D textPath {};
    EXPECT_EQ(temeraire::layoutTextRunToPath("TEM", { 10.0F, 100.0F }, 32.0F, textPath), temeraire::Status::Ok);
    EXPECT_GT(textPath.edgeCount(), 0U);
}

TEST(TemeraireR2, CommandStackWindingPrefixAndDirtyTiles)
{
    temeraire::CommandList2D list {};
    for (size_t i = 0U; i < temeraire::kMaxStateStackDepth; ++i) {
        EXPECT_EQ(list.pushState(), temeraire::Status::Ok);
    }
    EXPECT_EQ(list.pushState(), temeraire::Status::OutOfBounds);
    EXPECT_EQ(list.popState(), temeraire::Status::Ok);

    temeraire::Path2D bigRect {};
    EXPECT_EQ(bigRect.addRect(0.0F, 0.0F, 80.0F, 80.0F), temeraire::Status::Ok);
    temeraire::Brush2D brush {};
    brush.kind  = temeraire::BrushKind::Solid;
    brush.solid = { 1.0F, 0.0F, 0.0F, 1.0F };
    EXPECT_EQ(list.recordFill(bigRect, brush, temeraire::FillRule::NonZero), temeraire::Status::Ok);

    // Interior micro-tile (32, 32) lies strictly right of the left edge at x=0 and must fill to 1.0.
    float cov[256] {};
    temeraire::rasteriseTile16x16Coverage(list.commands()[0], 32, 32, cov);
    EXPECT_NEAR(cov[0], 1.0F, 1.0e-4F);
    EXPECT_NEAR(cov[255], 1.0F, 1.0e-4F);

    OwnedTarget ot;
    ASSERT_TRUE(ot.init(128U, 128U, 1U));
    ot.target.clear({ 0.0F, 0.0F, 1.0F, 1.0F });
    temeraire::DamageTracker dmg {};
    ASSERT_EQ(dmg.reset(128U, 128U), temeraire::Status::Ok);
    dmg.markTileDirty(0U, 0U); // Leave tile (1, 0) clean.
    EXPECT_EQ(temeraire::renderCommandList2D(list, ot.target, dmg), temeraire::Status::Ok);
    EXPECT_NEAR(ot.resCol[(20U * 128U) + 20U].r, 1.0F, 1.0e-4F);
    EXPECT_NEAR(ot.resCol[(20U * 128U) + 70U].b, 1.0F, 1.0e-4F);
}

TEST(TemeraireR3, ClippingSharedDiagonalTopLeftAndMsaaPicking)
{
    temeraire::ClipVertex3D c0 {};
    c0.clip = { -2.0F, -2.0F, 0.5F, 1.0F };
    temeraire::ClipVertex3D c1 {};
    c1.clip = { 2.0F, -2.0F, 0.5F, 1.0F };
    temeraire::ClipVertex3D c2 {};
    c2.clip = { 0.0F, 2.0F, 0.5F, 1.0F };
    temeraire::ClippedTriangleFan fan {};
    EXPECT_EQ(temeraire::clipTriangleToFrustum(c0, c1, c2, fan), temeraire::Status::Ok);
    EXPECT_GT(fan.count, 0U);
    EXPECT_LE(fan.count, temeraire::kMaxClippedTriangles);

    // Two counter-clockwise triangles sharing an internal diagonal covering [2, 10) x [2, 10).
    OwnedTarget ot;
    ASSERT_TRUE(ot.init(16U, 16U, 4U));
    ot.target.clear({ 0.0F, 0.0F, 0.0F, 1.0F });
    temeraire::ScreenTriangle3D tA {};
    tA.entityId         = 11U;
    tA.screenPos[0]     = { 2.0F, 2.0F };
    tA.screenPos[1]     = { 2.0F, 10.0F };
    tA.screenPos[2]     = { 10.0F, 10.0F };
    tA.ndcDepth[0]      = 0.5F;
    tA.ndcDepth[1]      = 0.5F;
    tA.ndcDepth[2]      = 0.5F;
    tA.invW[0]          = 1.0F;
    tA.invW[1]          = 1.0F;
    tA.invW[2]          = 1.0F;
    tA.minX             = 2;
    tA.minY             = 2;
    tA.maxX             = 10;
    tA.maxY             = 10;
    tA.attrs[0].tint    = { 1.0F, 0.0F, 0.0F };
    tA.attrs[1].tint    = { 1.0F, 0.0F, 0.0F };
    tA.attrs[2].tint    = { 1.0F, 0.0F, 0.0F };
    tA.attrs[0].opacity = 1.0F;
    tA.attrs[1].opacity = 1.0F;
    tA.attrs[2].opacity = 1.0F;

    temeraire::ScreenTriangle3D tB = tA;
    tB.entityId                    = 22U;
    tB.screenPos[0]                = { 2.0F, 2.0F };
    tB.screenPos[1]                = { 10.0F, 10.0F };
    tB.screenPos[2]                = { 10.0F, 2.0F };
    tB.attrs[0].tint               = { 0.0F, 1.0F, 0.0F };
    tB.attrs[1].tint               = { 0.0F, 1.0F, 0.0F };
    tB.attrs[2].tint               = { 0.0F, 1.0F, 0.0F };

    const temeraire::TileRect bin { 0U, 0U, 16U, 16U };
    temeraire::rasteriseTriangleInBin16x16(tA, bin, ot.target, nullptr, nullptr);
    temeraire::rasteriseTriangleInBin16x16(tB, bin, ot.target, nullptr, nullptr);
    EXPECT_EQ(temeraire::queryPickedEntity(ot.target, 3, 8), 11U);
    EXPECT_EQ(temeraire::queryPickedEntity(ot.target, 8, 3), 22U);
    EXPECT_EQ(temeraire::queryPickedEntity(ot.target, 0, 0), 0U);
    EXPECT_EQ(temeraire::queryPickedEntity(ot.target, 99, 99), 0U);

    // Zero-opacity triangle closer to camera must not override picking ID.
    temeraire::ScreenTriangle3D ghost = tA;
    ghost.entityId                    = 99U;
    ghost.ndcDepth[0]                 = 0.9F;
    ghost.ndcDepth[1]                 = 0.9F;
    ghost.ndcDepth[2]                 = 0.9F;
    ghost.attrs[0].opacity            = 0.0F;
    ghost.attrs[1].opacity            = 0.0F;
    ghost.attrs[2].opacity            = 0.0F;
    temeraire::rasteriseTriangleInBin16x16(ghost, bin, ot.target, nullptr, nullptr);
    EXPECT_EQ(temeraire::queryPickedEntity(ot.target, 3, 8), 11U);

    temeraire::TranslucentEntry in[2] { { tA, 2.0F }, { tB, 5.0F } };
    temeraire::TranslucentBatch batch {};
    EXPECT_EQ(temeraire::buildSortedTranslucentBatch(in, 2U, batch), temeraire::Status::Ok);
    EXPECT_GE(batch.drawCount, 2U);
    ot.target.resolve();
    temeraire::applyEditorOverlayPass(
        ot.target, temeraire::EditorOverlayConfig { true, 11U, { 1.0F, 1.0F, 0.0F, 1.0F } });
    EXPECT_EQ(temeraire::queryPickedEntity(ot.target, 0, 0), 0U);
}

TEST(TemeraireR4, MaterialsShadowsOcclusionProbesAndWeather)
{
    temeraire::Rgba8 col[4] {
        { 128U, 128U, 128U, 200U },
        { 128U, 128U, 128U, 200U },
        { 128U, 128U, 128U, 200U },
        { 128U, 128U, 128U, 200U },
    };
    temeraire::Rgba8 resp[4] {
        { 128U, 128U, 128U, 255U },
        { 128U, 128U, 128U, 255U },
        { 128U, 128U, 128U, 255U },
        { 128U, 128U, 128U, 255U },
    };
    temeraire::DetailLayerView layer { col, resp };
    temeraire::MaterialLibraryView lib { 2U, 1U, &layer, 1U, 0U, 0U };
    EXPECT_EQ(temeraire::validateMaterialLibrary(lib), temeraire::Status::Ok);

    temeraire::FragmentInput3D fin {};
    fin.detailLayer = 1U;
    fin.opacity     = 0.2F;
    temeraire::ShadingContext ctx {};
    ctx.materials = &lib;
    EXPECT_EQ(temeraire::shadeSurfaceSample(fin, ctx).a, 0.0F);
    fin.opacity = 1.0F;
    EXPECT_GT(temeraire::shadeSurfaceSample(fin, ctx).r, 0.0F);

    const temeraire::Vec3 snapped = temeraire::snapSunShadowOrigin({ 3.37F, 0.0F, 1.91F }, 100U, 20.0F);
    EXPECT_NEAR(std::fmod(snapped.x, 0.4F), 0.0F, 1.0e-4F);

    OwnedTarget ot;
    ASSERT_TRUE(ot.init(16U, 16U, 1U));
    ot.target.clear({ 0.4F, 0.4F, 0.4F, 1.0F });
    std::vector<float> vis(64U, 0.0F);
    std::vector<temeraire::Vec3> bounce(64U);
    temeraire::OcclusionOutput aoOut { 0U, 0U, vis.data(), bounce.data(), 64U };
    EXPECT_EQ(temeraire::evaluateHalfResOcclusion(ot.target, aoOut), temeraire::Status::Ok);
    EXPECT_EQ(aoOut.width, 8U);

    temeraire::Vec3 facesA[6] {};
    temeraire::Vec3 facesB[6] {};
    facesA[0] = { 1.0F, 1.0F, 1.0F };
    facesB[0] = { 0.0F, 0.0F, 1.0F };
    temeraire::InteriorProbeBox probes[2] {
        { { 0.0F, 0.0F, 0.0F }, { 2.0F, 2.0F, 2.0F }, 0.0F, 1U, facesA, nullptr, 2U },
        { { 0.0F, -2.0F, 0.0F }, { 2.0F, 0.0F, 2.0F }, 0.0F, 1U, facesB, nullptr, 0U },
    };
    const temeraire::Vec3 rad = temeraire::sampleInteriorRadiance(probes, 2U, { 1.0F, 0.0F, 1.0F }, {});
    EXPECT_NEAR(rad.x, 0.5F, 1.0e-4F);
    EXPECT_NEAR(rad.z, 1.0F, 1.0e-4F);

    temeraire::Vec3 baked[6] {};
    temeraire::LightBakeConfig bake {};
    bake.resolution = 1U;
    bake.bounces    = 1U;
    EXPECT_EQ(temeraire::bakeInteriorFaces(bake, facesA, baked, 6U), temeraire::Status::Ok);
    EXPECT_GT(baked[1].x, 0.0F);

    const temeraire::RainCell wetCell { 0.0F, -10.0F, 4.0F, 0.0F };
    const temeraire::Vec3 wetCol = temeraire::evaluateWetAndPuddle(wetCell, { 0.8F, 0.8F, 0.8F });
    EXPECT_LT(wetCol.x, 0.8F);
}

TEST(TemeraireR5, DisjointPartitionSimdParityOpenClFallbackAndKernelPresence)
{
    temeraire::DamageTracker dmg {};
    ASSERT_EQ(dmg.reset(1920U, 1080U), temeraire::Status::Ok);
    dmg.markRectDirty(0, 0, 512, 512);
    temeraire::TilePartition part {};
    EXPECT_EQ(temeraire::partitionDirtyTiles(dmg, 16U, part), temeraire::Status::Ok);
    EXPECT_TRUE(temeraire::verifyPartitionDisjoint(part));
    temeraire::TilePartition badPart = part;
    badPart.queues[0].count          = temeraire::kMaxTileCount + 1U;
    EXPECT_FALSE(temeraire::verifyPartitionDisjoint(badPart));

    OwnedTarget a;
    OwnedTarget b;
    ASSERT_TRUE(a.init(128U, 128U, 1U));
    ASSERT_TRUE(b.init(128U, 128U, 1U));
    a.target.clear({ 0.2F, 0.4F, 0.6F, 1.0F });
    b.target.clear({ 0.2F, 0.4F, 0.6F, 1.0F });
    temeraire::DamageTracker smallDmg {};
    ASSERT_EQ(smallDmg.reset(128U, 128U), temeraire::Status::Ok);
    smallDmg.markTileDirty(0U, 0U);
    temeraire::TilePartition smallPart {};
    ASSERT_EQ(temeraire::partitionDirtyTiles(smallDmg, 4U, smallPart), temeraire::Status::Ok);
    EXPECT_EQ(temeraire::executeSolidBlendTiles(a.target, smallPart, { 0.3F, 0.1F, 0.2F, 0.5F }, false),
        temeraire::Status::Ok);
    EXPECT_EQ(temeraire::executeSolidBlendTiles(b.target, smallPart, { 0.3F, 0.1F, 0.2F, 0.5F }, true),
        temeraire::Status::Ok);
    EXPECT_NEAR(a.resCol[0].r, b.resCol[0].r, 1.0e-6F);
    EXPECT_NEAR(a.resCol[0].g, b.resCol[0].g, 1.0e-6F);
    EXPECT_NEAR(a.resCol[0].b, b.resCol[0].b, 1.0e-6F);

    temeraire::OpenClBackendState state {};
    temeraire::OpenClFaultHooks hooks { true, false, false };
    EXPECT_EQ(temeraire::initialiseOpenClTileBackend(state, "/nonexistent/libOpenCL.so", hooks), temeraire::Status::Ok);
    EXPECT_TRUE(state.fellBackToCpu);
    EXPECT_EQ(state.liveHandles, 0U);
    EXPECT_EQ(temeraire::executeOpenClWithFallback(state, b.target, smallPart, { 0.1F, 0.1F, 0.1F, 0.2F }),
        temeraire::Status::Ok);
    temeraire::releaseOpenClTileBackend(state);
    EXPECT_EQ(state.liveHandles, 0U);

#ifdef TEMERAIRE_KERNEL_FILE
    std::ifstream in(TEMERAIRE_KERNEL_FILE);
    ASSERT_TRUE(in.is_open());
    const std::string src((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    EXPECT_NE(src.find("temeraire_shade_tile2d"), std::string::npos);
    EXPECT_NE(src.find("temeraire_resolve_pick"), std::string::npos);
    EXPECT_NE(src.find("temeraire_encode_srgb"), std::string::npos);
#endif
}

TEST(TemeraireR6, FacadesDiagnosticsPerformanceAndMemoryBudget)
{
    {
        OwnedTarget ot;
        ASSERT_TRUE(ot.init(640U, 360U, 4U));
        temeraire::RendererFacade facade {};
        ASSERT_EQ(facade.setSamples(4U), temeraire::Status::Ok);
        const temeraire::AttachmentArena arena {
            ot.msaaCol.data(),
            ot.msaaId.data(),
            ot.msaaDepth.data(),
            ot.resCol.data(),
            ot.resId.data(),
            ot.msaaCol.size(),
            ot.resCol.size(),
        };
        ASSERT_EQ(facade.bindTarget({ 640U, 360U }, arena), temeraire::Status::Ok);
        temeraire::Vertex3D tri[3] {
            { { -1.0F, -1.0F, 0.0F }, { 0.0F, 0.0F, 1.0F }, { 1.0F, 0.5F, 0.2F }, 1.0F, 1.0F },
            { { 1.0F, -1.0F, 0.0F }, { 0.0F, 0.0F, 1.0F }, { 1.0F, 0.5F, 0.2F }, 1.0F, 1.0F },
            { { 0.0F, 1.0F, 0.0F }, { 0.0F, 0.0F, 1.0F }, { 1.0F, 0.5F, 0.2F }, 1.0F, 1.0F },
        };
        temeraire::DrawSubmission3D draw { 42U, temeraire::Mat4::identity(), { tri, 3U }, { 0.0F, 1.0F } };
        temeraire::SceneFrame3D frame {};
        frame.view.eye  = { 0.0F, 0.0F, 4.0F };
        frame.draws     = &draw;
        frame.drawCount = 1U;
        EXPECT_EQ(facade.render(frame), temeraire::Status::Ok);
        EXPECT_EQ(facade.pick(320, 180), 42U);
        EXPECT_GT(facade.pixel(320, 180).r, 150U);
    }

    // Performance check: 1920x1080 1x aliased SIMD frame under 16.6 ms and < 64 MB RSS.
    const size_t hdPixels = 1920U * 1080U;
    std::vector<temeraire::LinearRgba> hdColour(hdPixels, temeraire::LinearRgba {});
    std::vector<uint32_t> hdPick(hdPixels, 0U);
    std::vector<float> hdDepth(hdPixels, 0.0F);
    const temeraire::AttachmentArena hdArena {
        hdColour.data(),
        hdPick.data(),
        hdDepth.data(),
        hdColour.data(),
        hdPick.data(),
        hdPixels,
        hdPixels,
    };
    temeraire::RenderTarget hdTarget {};
    ASSERT_EQ(hdTarget.bind({ 1920U, 1080U }, 1U, hdArena), temeraire::Status::Ok);
    temeraire::DamageTracker hdDmg {};
    ASSERT_EQ(hdDmg.reset(1920U, 1080U), temeraire::Status::Ok);
    hdDmg.markRectDirty(0, 0, 1920, 1080);
    temeraire::TilePartition hdPart {};
    ASSERT_EQ(temeraire::partitionDirtyTiles(hdDmg, 4U, hdPart), temeraire::Status::Ok);
    const auto t0 = std::chrono::steady_clock::now();
    ASSERT_EQ(
        temeraire::executeSolidBlendTiles(hdTarget, hdPart, { 0.1F, 0.2F, 0.3F, 0.5F }, true), temeraire::Status::Ok);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
#if defined(__OPTIMIZE__)
#if defined(__has_feature)
#if !defined(__SANITIZE_ADDRESS__) && !__has_feature(address_sanitizer)
    EXPECT_LT(ms, 16.6);
#endif
#elif !defined(__SANITIZE_ADDRESS__)
    EXPECT_LT(ms, 16.6);
#endif
#endif

    char diagBuf[128] {};
    const temeraire::FrameDiagnostics diag {
        temeraire::BackendKind::CpuSimd4,
        hdDmg.dirtyTileCount(),
        hdDmg.tileCols() * hdDmg.tileRows(),
        static_cast<float>(ms),
        temeraire::InspectionMode::HighContrastWireframe,
    };
    EXPECT_GT(temeraire::formatDiagnosticsText(diag, diagBuf, sizeof(diagBuf)), 0U);
    EXPECT_NE(std::strstr(diagBuf, "CPU_SIMD4"), nullptr);
    EXPECT_NE(std::strstr(diagBuf, "HC_WIRE"), nullptr);

    // Regression checks: Shadow NaN UV safety and OpenCL fault-injection rollback.
    float sunDepth[4] { 1.0F, 1.0F, 1.0F, 1.0F };
    temeraire::ShadowMapSet sms { 2U, 10.0F, {}, sunDepth, 0U, nullptr, 0U };
    EXPECT_EQ(
        temeraire::sampleSunShadowVisibility(sms, { std::numeric_limits<float>::quiet_NaN(), 0.0F, 0.0F }, 0.5F), 1.0F);
    EXPECT_EQ(temeraire::renderHighContrastWireframe(hdTarget), temeraire::Status::Ok);

    struct rusage usage {};
    ASSERT_EQ(getrusage(RUSAGE_SELF, &usage), 0);
#if defined(__has_feature)
#if !defined(__SANITIZE_ADDRESS__) && !__has_feature(address_sanitizer)
    EXPECT_LT(usage.ru_maxrss, 65536L);
#endif
#elif !defined(__SANITIZE_ADDRESS__)
    EXPECT_LT(usage.ru_maxrss, 65536L);
#endif
}

TEST(TemeraireR1, CoverageEdgesColourFormatsAndTargetBlit)
{
    EXPECT_EQ(temeraire::clampLinearUnit(-0.5F), 0.0F);
    EXPECT_EQ(temeraire::clampLinearUnit(2.0F), 1.0F);
    EXPECT_NEAR(temeraire::halfToFloat(0xBC00U), -1.0F, 1.0e-5F);
    EXPECT_EQ(temeraire::halfToFloat(0x0000U), 0.0F);
    EXPECT_NEAR(temeraire::srgbChannelToLinear(0.02F), 0.02F / 12.92F, 1.0e-5F);

    const temeraire::LinearRgba sample { 0.2F, 0.5F, 0.8F, 0.9F };
    const temeraire::PixelFormat fmts[6] {
        temeraire::PixelFormat::Rgba8Srgb,
        temeraire::PixelFormat::Rgbx32Srgb,
        temeraire::PixelFormat::Bgrx32Srgb,
        temeraire::PixelFormat::Rgba8Linear,
        temeraire::PixelFormat::Rgb10A2Linear,
        temeraire::PixelFormat::Rgba16Float,
    };
    for (const temeraire::PixelFormat fmt : fmts) {
        if (fmt == temeraire::PixelFormat::Rgba16Float) {
            const temeraire::LinearRgba hdr { 2.5F, 0.5F, 0.25F, 0.75F };
            const uint64_t word64 = temeraire::encodeLinearToRgba16Float(hdr);
            const temeraire::LinearRgba dec
                = temeraire::decodePixelToLinear(static_cast<uint32_t>(word64 & 0xFFFFFFFFULL),
                    temeraire::PixelFormat::Rgba16Float, static_cast<uint32_t>(word64 >> 32U));
            EXPECT_NEAR(dec.r, hdr.r, 0.01F);
            EXPECT_NEAR(dec.g, hdr.g, 0.01F);
            EXPECT_NEAR(dec.b, hdr.b, 0.01F);
            EXPECT_NEAR(dec.a, hdr.a, 0.01F);
            continue;
        }
        const uint32_t word             = temeraire::encodeLinearToFormat(sample, fmt);
        const temeraire::LinearRgba dec = temeraire::decodePixelToLinear(word, fmt);
        EXPECT_NEAR(dec.r, sample.r, 0.02F);
        EXPECT_NEAR(dec.g, sample.g, 0.02F);
        EXPECT_NEAR(dec.b, sample.b, 0.02F);
    }

    temeraire::MultiRegionSurface bad {};
    EXPECT_EQ(temeraire::validateSurfaceLayout(bad), temeraire::Status::OutOfBounds);
    bad.width        = 4U;
    bad.height       = 4U;
    bad.segmentCount = 1U;
    bad.pitchBytes   = 8U;
    EXPECT_EQ(temeraire::validateSurfaceLayout(bad), temeraire::Status::InvalidArgument);
    bad.pitchBytes = 16U;
    EXPECT_EQ(temeraire::validateSurfaceLayout(bad), temeraire::Status::InvalidArgument);
    std::vector<uint8_t> smallBuf(64U, 0U);
    bad.segments[0] = { smallBuf.data(), 4194308U };
    EXPECT_EQ(temeraire::validateSurfaceLayout(bad), temeraire::Status::OutOfBounds);
    bad.segments[0] = { smallBuf.data(), 32U };
    EXPECT_EQ(temeraire::validateSurfaceLayout(bad), temeraire::Status::OutOfBounds);
    bad.segments[0] = { smallBuf.data(), 64U };
    uint32_t word   = 0U;
    EXPECT_EQ(temeraire::readSurfacePixelWord(bad, 0U, 0U, nullptr), temeraire::Status::OutOfBounds);

    temeraire::RenderTarget unbound {};
    EXPECT_EQ(temeraire::readResolvedPixel(unbound, 0, 0).a, 0U);
    EXPECT_EQ(temeraire::blitTargetLinearScaled(unbound, bad), temeraire::Status::InvalidState);
    temeraire::DamageTracker dmg {};
    ASSERT_EQ(dmg.reset(4U, 4U), temeraire::Status::Ok);
    dmg.markTileDirty(0U, 0U);
    EXPECT_EQ(temeraire::copyDirtyTilesToSurface(unbound, dmg, bad), temeraire::Status::InvalidState);

    OwnedTarget ot;
    ASSERT_TRUE(ot.init(4U, 4U, 1U));
    ot.target.clear({ 0.2F, 0.4F, 0.8F, 1.0F });
    std::vector<uint8_t> scaledBuf(8U * 8U * 4U, 0U);
    temeraire::MultiRegionSurface scaled {};
    scaled.width        = 8U;
    scaled.height       = 8U;
    scaled.pitchBytes   = 32U;
    scaled.format       = temeraire::PixelFormat::Rgba8Linear;
    scaled.segmentCount = 1U;
    scaled.segments[0]  = { scaledBuf.data(), static_cast<uint32_t>(scaledBuf.size()) };
    EXPECT_EQ(temeraire::blitTargetLinearScaled(ot.target, scaled), temeraire::Status::Ok);
    EXPECT_EQ(temeraire::copyDirtyTilesToSurface(ot.target, dmg, scaled), temeraire::Status::InvalidArgument);
    EXPECT_EQ(temeraire::copyDirtyTilesToSurface(ot.target, dmg, bad), temeraire::Status::Ok);
    EXPECT_GT(temeraire::readSurfacePixelWord(bad, 1U, 1U, &word) == temeraire::Status::Ok ? word : 0U, 0U);
}

TEST(TemeraireR2, CoverageBrushesCurvesStrokesAndEvenOdd)
{
    temeraire::Brush2D brush {};
    brush.kind = temeraire::BrushKind::LinearGradient;
    brush.p0   = { 0.0F, 0.0F };
    brush.p1   = { 0.0F, 0.0F };
    EXPECT_EQ(temeraire::evaluateBrush2D(brush, 5.0F, 5.0F).a, 1.0F);
    brush.p1                        = { 10.0F, 0.0F };
    brush.stopCount                 = 2U;
    brush.stops[0]                  = { 0.0F, { 1.0F, 0.0F, 0.0F, 1.0F } };
    brush.stops[1]                  = { 1.0F, { 0.0F, 0.0F, 1.0F, 1.0F } };
    const temeraire::LinearRgba mid = temeraire::evaluateBrush2D(brush, 5.0F, 0.0F);
    EXPECT_NEAR(mid.r, 0.5F, 1.0e-4F);
    EXPECT_NEAR(mid.b, 0.5F, 1.0e-4F);
    EXPECT_NEAR(temeraire::evaluateBrush2D(brush, -5.0F, 0.0F).r, 1.0F, 1.0e-4F);
    EXPECT_NEAR(temeraire::evaluateBrush2D(brush, 20.0F, 0.0F).b, 1.0F, 1.0e-4F);
    brush.kind   = temeraire::BrushKind::RadialGradient;
    brush.radius = 10.0F;
    EXPECT_NEAR(temeraire::evaluateBrush2D(brush, 0.0F, 5.0F).r, 0.5F, 1.0e-4F);
    brush.radius = 0.0F;
    EXPECT_NEAR(temeraire::evaluateBrush2D(brush, 1.0F, 1.0F).b, 1.0F, 1.0e-4F);

    temeraire::Path2D path {};
    EXPECT_EQ(path.moveTo(std::numeric_limits<float>::quiet_NaN(), 0.0F), temeraire::Status::InvalidArgument);
    EXPECT_EQ(path.moveTo(0.0F, 0.0F), temeraire::Status::Ok);
    EXPECT_EQ(path.cubicTo({ 10.0F, 30.0F }, { 30.0F, 30.0F }, { 40.0F, 0.0F }, 0.1F), temeraire::Status::Ok);
    EXPECT_EQ(path.close(), temeraire::Status::Ok);

    temeraire::StrokeStyle style {};
    style.width = -1.0F;
    temeraire::Path2D out {};
    EXPECT_EQ(temeraire::expandStrokePath(path, style, out), temeraire::Status::InvalidArgument);
    style.width = 4.0F;
    style.cap   = temeraire::LineCap::Square;
    style.join  = temeraire::LineJoin::Bevel;
    EXPECT_EQ(temeraire::expandStrokePath(path, style, out), temeraire::Status::Ok);
    style.cap  = temeraire::LineCap::Round;
    style.join = temeraire::LineJoin::Round;
    temeraire::Path2D tiny {};
    ASSERT_EQ(tiny.moveTo(0.0F, 0.0F), temeraire::Status::Ok);
    ASSERT_EQ(tiny.lineTo(10.0F, 0.0F), temeraire::Status::Ok);
    ASSERT_EQ(tiny.lineTo(10.0F, 10.0F), temeraire::Status::Ok);
    EXPECT_EQ(temeraire::expandStrokePath(tiny, style, out), temeraire::Status::Ok);
    style.cap        = temeraire::LineCap::Butt;
    style.join       = temeraire::LineJoin::Mitre;
    style.mitreLimit = 10.0F;
    EXPECT_EQ(temeraire::expandStrokePath(tiny, style, out), temeraire::Status::Ok);

    temeraire::CommandList2D list {};
    temeraire::Path2D nested {};
    ASSERT_EQ(nested.addRect(0.0F, 0.0F, 16.0F, 16.0F), temeraire::Status::Ok);
    ASSERT_EQ(nested.addRect(4.0F, 4.0F, 8.0F, 8.0F), temeraire::Status::Ok);
    brush.kind = temeraire::BrushKind::Solid;
    EXPECT_EQ(list.recordFill(nested, brush, temeraire::FillRule::EvenOdd), temeraire::Status::Ok);
    float cov[256] {};
    temeraire::rasteriseTile16x16Coverage(list.commands()[0], 0, 0, cov);
    EXPECT_NEAR(cov[(8U * 16U) + 8U], 0.0F, 1.0e-4F);
}

TEST(TemeraireR3, CoverageBinnerTranslucencyAndInspectionPass)
{
    temeraire::TileBinList bin {};
    EXPECT_EQ(
        temeraire::binTrianglesToTile(nullptr, 1U, { 0U, 0U, 16U, 16U }, bin), temeraire::Status::InvalidArgument);
    std::vector<temeraire::ScreenTriangle3D> tris(temeraire::kMaxBinnedTriangles + 2U);
    for (auto& t : tris) {
        t.screenPos[0]     = { 1.0F, 1.0F };
        t.screenPos[1]     = { 5.0F, 1.0F };
        t.screenPos[2]     = { 1.0F, 5.0F };
        t.ndcDepth[0]      = 0.5F;
        t.ndcDepth[1]      = 0.5F;
        t.ndcDepth[2]      = 0.5F;
        t.invW[0]          = 1.0F;
        t.invW[1]          = 1.0F;
        t.invW[2]          = 1.0F;
        t.minX             = 1;
        t.minY             = 1;
        t.maxX             = 5;
        t.maxY             = 5;
        t.attrs[0].tint    = { 1.0F, 0.0F, 0.0F };
        t.attrs[0].opacity = 0.6F;
    }
    EXPECT_EQ(temeraire::binTrianglesToTile(tris.data(), 2U, { 0U, 0U, 16U, 16U }, bin), temeraire::Status::Ok);
    EXPECT_EQ(bin.count, 2U);
    EXPECT_EQ(temeraire::binTrianglesToTile(tris.data(), tris.size(), { 0U, 0U, 16U, 16U }, bin),
        temeraire::Status::OutOfBounds);

    temeraire::TranslucentEntry disjoint { tris[0], 10.0F };
    disjoint.triangle.minX = 100;
    disjoint.triangle.maxX = 110;
    temeraire::TranslucentEntry crossA { tris[0], 5.0F };
    crossA.triangle.ndcDepth[0] = 0.2F;
    crossA.triangle.ndcDepth[2] = 0.8F;
    temeraire::TranslucentEntry crossB { tris[1], 3.0F };
    crossB.triangle.ndcDepth[0] = 0.4F;
    crossB.triangle.ndcDepth[2] = 0.9F;
    temeraire::TranslucentEntry in[3] { disjoint, crossA, crossB };
    temeraire::TranslucentBatch batch {};
    EXPECT_EQ(temeraire::buildSortedTranslucentBatch(nullptr, 1U, batch), temeraire::Status::InvalidArgument);
    EXPECT_EQ(temeraire::buildSortedTranslucentBatch(in, 3U, batch), temeraire::Status::Ok);
    EXPECT_EQ(batch.count, 4U);

    OwnedTarget ot;
    ASSERT_TRUE(ot.init(8U, 8U, 1U));
    ot.target.clear({ 0.0F, 0.0F, 0.0F, 1.0F });
    temeraire::RenderTarget unbound {};
    EXPECT_EQ(temeraire::renderInspectionPass({}, unbound), temeraire::Status::InvalidState);
    EXPECT_EQ(
        temeraire::renderInspectionPass({ tris.data(), 1U, nullptr, 0U }, ot.target), temeraire::Status::OutOfBounds);
    float inspDepth[64] {};
    EXPECT_EQ(temeraire::renderInspectionPass({ tris.data(), 1U, inspDepth, 64U }, ot.target), temeraire::Status::Ok);
    EXPECT_GT(ot.resCol[(2U * 8U) + 2U].r, 0.2F);
}

TEST(TemeraireR4, CoverageShadowsSsaoEnvironmentAndWeather)
{
    EXPECT_EQ(temeraire::snapSunShadowOrigin({ 1.0F, 2.0F, 3.0F }, 0U, 10.0F).x, 1.0F);
    temeraire::ShadowMapSet sms {};
    sms.sunSize = 2U;
    EXPECT_EQ(temeraire::clearAndPrepareShadows(sms, nullptr, 0U), temeraire::Status::InvalidArgument);
    EXPECT_EQ(temeraire::clearAndPrepareShadows(sms, nullptr, temeraire::kMaxShadowPointLights + 1U),
        temeraire::Status::OutOfBounds);
    float sunDepth[4] {};
    float ptDepth[24] {};
    sms.sunDepth      = sunDepth;
    sms.sunExtentM    = 10.0F;
    sms.pointFaceSize = 2U;
    temeraire::PointLightInput pt { { 0.0F, 2.0F, 0.0F }, { 1.0F, 1.0F, 1.0F }, { 0.0F, -1.0F, 0.0F }, 5.0F };
    EXPECT_EQ(temeraire::clearAndPrepareShadows(sms, &pt, 1U), temeraire::Status::InvalidArgument);
    sms.pointDepths = ptDepth;
    EXPECT_EQ(temeraire::clearAndPrepareShadows(sms, &pt, 1U), temeraire::Status::Ok);
    sunDepth[3] = 0.2F;
    EXPECT_EQ(temeraire::sampleSunShadowVisibility(sms, { 0.0F, 0.0F, 0.0F }, 0.5F), 0.0F);
    EXPECT_EQ(temeraire::sampleSunShadowVisibility(sms, { 100.0F, 0.0F, 0.0F }, 0.5F), 1.0F);

    OwnedTarget ot;
    ASSERT_TRUE(ot.init(8U, 8U, 1U));
    ot.target.clear({ 0.5F, 0.5F, 0.5F, 1.0F });
    std::fill(ot.msaaDepth.begin(), ot.msaaDepth.end(), 0.5F);
    ot.msaaDepth[(2U * 8U) + 4U] = 0.8F;
    std::vector<float> vis(16U, 0.0F);
    std::vector<temeraire::Vec3> bounce(16U);
    temeraire::OcclusionOutput ao { 0U, 0U, vis.data(), bounce.data(), 16U };
    EXPECT_EQ(temeraire::evaluateHalfResOcclusion(ot.target, ao), temeraire::Status::Ok);
    EXPECT_LT(vis[(1U * 4U) + 1U], 1.0F);

    temeraire::SkyAtmosphereConfig sky {};
    sky.cloudCover               = 0.5F;
    const temeraire::Vec3 sunSky = temeraire::evaluateSkyRadiance(sky, sky.sunDirection);
    EXPECT_GT(sunSky.x, 0.5F);
    const temeraire::Vec3 hazed = temeraire::applyDistanceHaze({ 0.0F, 0.0F, 0.0F }, 500.0F, sky);
    EXPECT_GT(hazed.x, 0.0F);
    EXPECT_EQ(temeraire::applyDistanceHaze({ 0.2F, 0.2F, 0.2F }, -1.0F, sky).x, 0.2F);

    const temeraire::LinearRgba water = temeraire::sampleWaterSurface({ 1.0F, 0.0F, 2.0F }, 0.5F, 1.0F, 4.0F);
    EXPECT_GT(water.a, 0.2F);
    EXPECT_LT(water.a, 0.85F);
    const temeraire::RainCell sheltered { 0.0F, 10.0F, 4.0F, 0.0F };
    EXPECT_EQ(temeraire::evaluateWetAndPuddle(sheltered, { 0.8F, 0.8F, 0.8F }).x, 0.8F);
    EXPECT_EQ(temeraire::evaluateWetAndPuddle({ 0.0F, 0.0F, 0.0F, 0.0F }, { 0.7F, 0.7F, 0.7F }).x, 0.7F);

    EXPECT_EQ(
        temeraire::validateInteriorProbes(nullptr, temeraire::kMaxInteriorProbes + 1U), temeraire::Status::OutOfBounds);
    EXPECT_EQ(temeraire::validateInteriorProbes(nullptr, 1U), temeraire::Status::InvalidArgument);
    EXPECT_EQ(temeraire::validateInteriorProbes(nullptr, 0U), temeraire::Status::Ok);
    temeraire::Vec3 faces[6] { { 0.5F, 0.5F, 0.5F } };
    temeraire::Vec3 gains[1] { { 0.2F, 0.4F, 0.6F } };
    temeraire::InteriorProbeBox goodProbe { { 0.0F, 0.0F, 0.0F }, { 1.0F, 1.0F, 1.0F }, 0.0F, 1U, faces, gains, 0U };
    EXPECT_EQ(temeraire::validateInteriorProbes(&goodProbe, 1U), temeraire::Status::Ok);
    EXPECT_GT(temeraire::sampleInteriorRadiance(&goodProbe, 1U, { 0.5F, 0.5F, 0.5F }, { 1.0F, 1.0F, 1.0F }).z, 0.9F);
    EXPECT_EQ(temeraire::sampleInteriorRadiance(&goodProbe, 1U, { 5.0F, 5.0F, 5.0F }, {}).x, 0.0F);
    temeraire::InteriorProbeBox badProbe {};
    EXPECT_EQ(temeraire::validateInteriorProbes(&badProbe, 1U), temeraire::Status::InvalidArgument);

    temeraire::MaterialLibraryView badLib { 2U, 1U, nullptr, 0U, 0U, 0U };
    EXPECT_EQ(temeraire::validateMaterialLibrary(badLib), temeraire::Status::InvalidArgument);
    EXPECT_EQ(temeraire::validateMaterialLibrary({ 0U, 0U, nullptr, 0U, 0U, 0U }), temeraire::Status::Ok);
    temeraire::DetailLayerView nullLayer { nullptr, nullptr };
    badLib.layers = &nullLayer;
    EXPECT_EQ(temeraire::validateMaterialLibrary(badLib), temeraire::Status::InvalidArgument);
    EXPECT_EQ(temeraire::sampleDetailLayer(badLib, 1U, { 0.5F, 0.5F }).roughness, 1.0F);
    temeraire::Rgba8 col[4] { { 128U, 128U, 128U, 200U } };
    temeraire::Rgba8 resp[4] { { 128U, 128U, 128U, 255U } };
    temeraire::DetailLayerView validLayer { col, resp };
    temeraire::MaterialLibraryView validLib { 2U, 1U, &validLayer, 0U, 0U, 0U };
    EXPECT_EQ(
        temeraire::sampleDetailLayer(validLib, 1U, { std::numeric_limits<float>::quiet_NaN(), 0.0F }).roughness, 1.0F);

    temeraire::FragmentInput3D fin {};
    fin.normal          = { 0.0F, 1.0F, 0.0F };
    fin.retroreflection = 0.5F;
    temeraire::ShadingContext ctx {};
    ctx.materials  = &validLib;
    ctx.lights[0]  = { { 1.0F, 1.0F, 0.0F }, { 2.0F, 1.0F, 0.5F }, { 0.0F, -1.0F, 0.0F }, 10.0F };
    ctx.lights[1]  = { { 50.0F, 0.0F, 0.0F }, { 1.0F, 1.0F, 1.0F }, { 0.0F, -1.0F, 0.0F }, 5.0F };
    ctx.lightCount = 2U;
    EXPECT_GT(temeraire::shadeSurfaceSample(fin, ctx).r, 0.0F);

    temeraire::DrawSubmission3D badDraw {};
    EXPECT_EQ(temeraire::validateMeshAndTransform(badDraw, nullptr), temeraire::Status::InvalidArgument);
    temeraire::Vertex3D twoVerts[2] {};
    badDraw.mesh = { twoVerts, 2U };
    EXPECT_EQ(temeraire::validateMeshAndTransform(badDraw, nullptr), temeraire::Status::InvalidArgument);
    temeraire::Vertex3D threeVerts[3] {};
    badDraw.mesh        = { threeVerts, 3U };
    badDraw.model.m[0]  = 0.0F;
    badDraw.model.m[5]  = 0.0F;
    badDraw.model.m[10] = 0.0F;
    EXPECT_EQ(temeraire::validateMeshAndTransform(badDraw, nullptr), temeraire::Status::InvalidArgument);

    temeraire::Path2D badPath {};
    EXPECT_EQ(badPath.lineTo(0.0F, 0.0F), temeraire::Status::InvalidState);
    EXPECT_EQ(badPath.close(), temeraire::Status::InvalidState);
    EXPECT_EQ(badPath.addRect(0.0F, 0.0F, -1.0F, 5.0F), temeraire::Status::InvalidArgument);
    EXPECT_EQ(badPath.quadTo({ 0.0F, 0.0F }, { 1.0F, 1.0F }, 0.1F), temeraire::Status::InvalidState);
    EXPECT_EQ(badPath.cubicTo({ 0.0F, 0.0F }, { 1.0F, 1.0F }, { 2.0F, 2.0F }, 0.1F), temeraire::Status::InvalidState);
}

TEST(TemeraireR5, CoverageOpenClRollbackStagesAndDiagnostics)
{
    auto& mock = temeraire::test::mockOpenClState();
    mock.reset();
    const temeraire::OpenClFaultHooks injected { false, false, false, &temeraire::test::mockApiTable() };

    temeraire::OpenClBackendState st {};
    EXPECT_EQ(
        temeraire::initialiseOpenClTileBackend(st, nullptr, { false, true, false, &temeraire::test::mockApiTable() }),
        temeraire::Status::Ok);
    EXPECT_TRUE(st.fellBackToCpu);
    EXPECT_EQ(st.liveHandles, 0U);
    EXPECT_EQ(st.releasedHandles, 3U);
    EXPECT_EQ(mock.liveObjects(), 0U);

    EXPECT_EQ(
        temeraire::initialiseOpenClTileBackend(st, nullptr, { false, false, true, &temeraire::test::mockApiTable() }),
        temeraire::Status::Ok);
    EXPECT_TRUE(st.fellBackToCpu);
    EXPECT_EQ(st.liveHandles, 0U);
    EXPECT_EQ(st.releasedHandles, 8U);
    EXPECT_EQ(mock.liveObjects(), 0U);

    mock.failAllocAfter = 1;
    EXPECT_EQ(temeraire::initialiseOpenClTileBackend(st, nullptr, injected), temeraire::Status::Ok);
    EXPECT_TRUE(st.fellBackToCpu);
    EXPECT_EQ(st.liveHandles, 0U);
    EXPECT_EQ(mock.liveObjects(), 0U);
    mock.failAllocAfter = -1;

    EXPECT_EQ(temeraire::initialiseOpenClTileBackend(st, nullptr, injected), temeraire::Status::Ok);
    EXPECT_FALSE(st.fellBackToCpu);
    EXPECT_EQ(st.activeBackend, temeraire::BackendKind::OpenClAccelerator);
    EXPECT_EQ(st.liveHandles, 7U);
    EXPECT_TRUE(mock.lastProgramHadAllKernels);

    OwnedTarget gpuTarget;
    OwnedTarget cpuTarget;
    ASSERT_TRUE(gpuTarget.init(128U, 128U, 1U));
    ASSERT_TRUE(cpuTarget.init(128U, 128U, 1U));
    gpuTarget.target.clear({ 0.2F, 0.4F, 0.6F, 1.0F });
    cpuTarget.target.clear({ 0.2F, 0.4F, 0.6F, 1.0F });
    temeraire::DamageTracker dmg {};
    ASSERT_EQ(dmg.reset(128U, 128U), temeraire::Status::Ok);
    dmg.markTileDirty(0U, 0U);
    dmg.markTileDirty(1U, 1U);
    temeraire::TilePartition part {};
    ASSERT_EQ(temeraire::partitionDirtyTiles(dmg, 4U, part), temeraire::Status::Ok);
    const temeraire::LinearRgba src { 0.3F, 0.1F, 0.2F, 0.5F };
    EXPECT_EQ(temeraire::executeOpenClWithFallback(st, gpuTarget.target, part, src), temeraire::Status::Ok);
    EXPECT_EQ(temeraire::executeSolidBlendTiles(cpuTarget.target, part, src, false), temeraire::Status::Ok);
    EXPECT_EQ(mock.kernelDispatches, 2U);
    for (size_t i = 0U; i < gpuTarget.resCol.size(); ++i) {
        EXPECT_NEAR(gpuTarget.resCol[i].r, cpuTarget.resCol[i].r, 1.0e-5F);
        EXPECT_NEAR(gpuTarget.resCol[i].g, cpuTarget.resCol[i].g, 1.0e-5F);
        EXPECT_NEAR(gpuTarget.resCol[i].b, cpuTarget.resCol[i].b, 1.0e-5F);
        EXPECT_NEAR(gpuTarget.resCol[i].a, cpuTarget.resCol[i].a, 1.0e-5F);
    }

    // Runtime enqueue failure falls back per tile without double blending.
    mock.failEnqueue = true;
    EXPECT_EQ(temeraire::executeOpenClWithFallback(st, gpuTarget.target, part, src), temeraire::Status::Ok);
    EXPECT_EQ(temeraire::executeSolidBlendTiles(cpuTarget.target, part, src, true), temeraire::Status::Ok);
    EXPECT_EQ(mock.kernelDispatches, 2U);
    EXPECT_NEAR(gpuTarget.resCol[0].r, cpuTarget.resCol[0].r, 1.0e-5F);

    temeraire::releaseOpenClTileBackend(st);
    EXPECT_EQ(st.liveHandles, 0U);
    EXPECT_EQ(mock.liveObjects(), 0U);

#ifdef TEMERAIRE_MOCK_OPENCL_LIB
    void* icdHandle = ::dlopen(TEMERAIRE_MOCK_OPENCL_LIB, RTLD_NOW | RTLD_LOCAL);
    ASSERT_NE(icdHandle, nullptr);
    using ResetFn     = void (*)();
    using DispatchFn  = std::uint32_t (*)();
    using LiveObjFn   = std::size_t (*)();
    ResetFn resetFn   = nullptr;
    DispatchFn dispFn = nullptr;
    LiveObjFn liveFn  = nullptr;
    void* symR        = ::dlsym(icdHandle, "temeraire_mock_opencl_reset");
    void* symD        = ::dlsym(icdHandle, "temeraire_mock_opencl_dispatch_count");
    void* symL        = ::dlsym(icdHandle, "temeraire_mock_opencl_live_objects");
    std::memcpy(&resetFn, &symR, sizeof(resetFn));
    std::memcpy(&dispFn, &symD, sizeof(dispFn));
    std::memcpy(&liveFn, &symL, sizeof(liveFn));
    ASSERT_NE(resetFn, nullptr);
    ASSERT_NE(dispFn, nullptr);
    ASSERT_NE(liveFn, nullptr);
    resetFn();
    temeraire::OpenClBackendState dlSt {};
    EXPECT_EQ(temeraire::initialiseOpenClTileBackend(dlSt, TEMERAIRE_MOCK_OPENCL_LIB, {}), temeraire::Status::Ok);
    EXPECT_EQ(dlSt.activeBackend, temeraire::BackendKind::OpenClAccelerator);
    EXPECT_EQ(dlSt.liveHandles, 7U);
    EXPECT_EQ(temeraire::executeOpenClWithFallback(dlSt, gpuTarget.target, part, src), temeraire::Status::Ok);
    EXPECT_EQ(dispFn(), 2U);
    temeraire::releaseOpenClTileBackend(dlSt);
    EXPECT_EQ(liveFn(), 0U);
    ::dlclose(icdHandle);
#endif

    temeraire::FrameDiagnostics diag { temeraire::BackendKind::OpenClAccelerator, 2U, 4U, 1.5F,
        temeraire::InspectionMode::Standard };
    char buf[64] {};
    EXPECT_EQ(temeraire::formatDiagnosticsText(diag, nullptr, 0U), 0U);
    EXPECT_GT(temeraire::formatDiagnosticsText(diag, buf, sizeof(buf)), 0U);
    EXPECT_NE(std::strstr(buf, "OPENCL"), nullptr);
    EXPECT_NE(std::strstr(buf, "STD"), nullptr);
    EXPECT_STREQ(temeraire::backendKindLabel(temeraire::BackendKind::CpuScalar), "CPU_SCALAR");
    temeraire::RenderTarget unbound {};
    EXPECT_EQ(temeraire::renderHighContrastWireframe(unbound), temeraire::Status::InvalidState);
}

TEST(TemeraireReviewRegressions, TranslucencyNormalMatrixHdrCommandListCommitAndGuards)
{
    // F-011: RenderTarget::arena() must expose const access only.
    static_assert(std::is_const_v<std::remove_reference_t<decltype(std::declval<temeraire::RenderTarget&>().arena())>>);

    // F-002: Two-layer translucent compositing preserves background in both submission orders.
    auto renderLayered = [](bool frontFirst) {
        OwnedTarget ot;
        EXPECT_TRUE(ot.init(128U, 128U, 2U));
        temeraire::RendererFacade facade {};
        EXPECT_EQ(facade.setSamples(2U), temeraire::Status::Ok);
        EXPECT_EQ(facade.bindTarget({ 128U, 128U }, ot.target.arena()), temeraire::Status::Ok);
        temeraire::Vertex3D bg[3] {
            { { -2.0F, -2.0F, -1.0F }, { 0.0F, 0.0F, 1.0F }, { 0.0F, 0.0F, 1.0F }, 1.0F, 1.0F },
            { { 2.0F, -2.0F, -1.0F }, { 0.0F, 0.0F, 1.0F }, { 0.0F, 0.0F, 1.0F }, 1.0F, 1.0F },
            { { 0.0F, 2.0F, -1.0F }, { 0.0F, 0.0F, 1.0F }, { 0.0F, 0.0F, 1.0F }, 1.0F, 1.0F },
        };
        temeraire::Vertex3D mid[3] {
            { { -2.0F, -2.0F, 0.0F }, { 0.0F, 0.0F, 1.0F }, { 0.0F, 1.0F, 0.0F }, 1.0F, 0.5F },
            { { 2.0F, -2.0F, 0.0F }, { 0.0F, 0.0F, 1.0F }, { 0.0F, 1.0F, 0.0F }, 1.0F, 0.5F },
            { { 0.0F, 2.0F, 0.0F }, { 0.0F, 0.0F, 1.0F }, { 0.0F, 1.0F, 0.0F }, 1.0F, 0.5F },
        };
        temeraire::Vertex3D front[3] {
            { { -2.0F, -2.0F, 1.0F }, { 0.0F, 0.0F, 1.0F }, { 1.0F, 0.0F, 0.0F }, 1.0F, 0.5F },
            { { 2.0F, -2.0F, 1.0F }, { 0.0F, 0.0F, 1.0F }, { 1.0F, 0.0F, 0.0F }, 1.0F, 0.5F },
            { { 0.0F, 2.0F, 1.0F }, { 0.0F, 0.0F, 1.0F }, { 1.0F, 0.0F, 0.0F }, 1.0F, 0.5F },
        };
        temeraire::DrawSubmission3D draws[3] {
            { 1U, temeraire::Mat4::identity(), { bg, 3U }, { 0.0F, 1.0F } },
            { frontFirst ? 3U : 2U, temeraire::Mat4::identity(), { frontFirst ? front : mid, 3U }, { 0.0F, 1.0F } },
            { frontFirst ? 2U : 3U, temeraire::Mat4::identity(), { frontFirst ? mid : front, 3U }, { 0.0F, 1.0F } },
        };
        temeraire::SceneFrame3D frame {};
        frame.view.eye  = { 0.0F, 0.0F, 4.0F };
        frame.draws     = draws;
        frame.drawCount = 3U;
        EXPECT_EQ(facade.render(frame), temeraire::Status::Ok);
        return ot.resCol[(64U * 128U) + 64U];
    };
    const temeraire::LinearRgba c1 = renderLayered(true);
    const temeraire::LinearRgba c2 = renderLayered(false);
    EXPECT_NEAR(c1.r, c2.r, 1.0e-4F);
    EXPECT_NEAR(c1.g, c2.g, 1.0e-4F);
    EXPECT_NEAR(c1.b, c2.b, 1.0e-4F);
    EXPECT_GT(c1.r, 0.4F);
    EXPECT_GT(c1.g, 0.2F);
    EXPECT_GT(c1.b, 0.1F);

    // Multi-pair translucent splitting reports pre-split drawCount.
    auto makeTri = [](float z0, float z1, float z2, uint32_t id) {
        temeraire::ScreenTriangle3D t {};
        t.entityId     = id;
        t.screenPos[0] = { 0.0F, 0.0F };
        t.screenPos[1] = { 10.0F, 0.0F };
        t.screenPos[2] = { 0.0F, 10.0F };
        t.ndcDepth[0]  = z0;
        t.ndcDepth[1]  = z1;
        t.ndcDepth[2]  = z2;
        t.maxX         = 10;
        t.maxY         = 10;
        return t;
    };
    temeraire::TranslucentEntry pairs[4] {
        { makeTri(0.1F, 0.9F, 0.5F, 1U), 0.5F },
        { makeTri(0.9F, 0.1F, 0.5F, 2U), 0.5F },
        { makeTri(0.2F, 0.8F, 0.5F, 3U), 0.5F },
        { makeTri(0.8F, 0.2F, 0.5F, 4U), 0.5F },
    };
    temeraire::TranslucentBatch batch {};
    EXPECT_EQ(temeraire::buildSortedTranslucentBatch(pairs, 4U, batch), temeraire::Status::Ok);
    EXPECT_EQ(batch.drawCount, 4U);
    EXPECT_GT(batch.count, 4U);

    // F-003: Inverse-transpose normal matrix under +90 deg Z rotation and non-uniform scale, plus NaN rejection.
    temeraire::Vertex3D unitTri[3] {
        { { 0.0F, 0.0F, 0.0F }, { 1.0F, 0.0F, 0.0F }, { 1.0F, 1.0F, 1.0F }, 1.0F, 1.0F },
        { { 1.0F, 0.0F, 0.0F }, { 1.0F, 0.0F, 0.0F }, { 1.0F, 1.0F, 1.0F }, 1.0F, 1.0F },
        { { 0.0F, 1.0F, 0.0F }, { 1.0F, 0.0F, 0.0F }, { 1.0F, 1.0F, 1.0F }, 1.0F, 1.0F },
    };
    temeraire::DrawSubmission3D rotDraw { 1U, temeraire::Mat4::identity(), { unitTri, 3U }, { 0.0F, 1.0F } };
    rotDraw.model.m[0] = 0.0F;
    rotDraw.model.m[1] = 1.0F;
    rotDraw.model.m[4] = -1.0F;
    rotDraw.model.m[5] = 0.0F;
    temeraire::Mat4 nm {};
    EXPECT_EQ(temeraire::validateMeshAndTransform(rotDraw, &nm), temeraire::Status::Ok);
    EXPECT_NEAR(nm.m[0], 0.0F, 1.0e-5F);
    EXPECT_NEAR(nm.m[1], 1.0F, 1.0e-5F);
    EXPECT_NEAR(nm.m[4], -1.0F, 1.0e-5F);
    temeraire::DrawSubmission3D scaleDraw { 1U, temeraire::Mat4::identity(), { unitTri, 3U }, { 0.0F, 1.0F } };
    scaleDraw.model.m[0] = 2.0F;
    EXPECT_EQ(temeraire::validateMeshAndTransform(scaleDraw, &nm), temeraire::Status::Ok);
    EXPECT_NEAR(nm.m[0], 0.5F, 1.0e-5F);
    EXPECT_NEAR(nm.m[5], 1.0F, 1.0e-5F);
    const float qnan = std::numeric_limits<float>::quiet_NaN();
    for (int field = 0; field < 4; ++field) {
        temeraire::Vertex3D bad[3] { unitTri[0], unitTri[1], unitTri[2] };
        if (field == 0) {
            bad[1].position.x = qnan;
        } else if (field == 1) {
            bad[1].normal.y = qnan;
        } else if (field == 2) {
            bad[1].uv.x = qnan;
        } else {
            bad[1].opacity = qnan;
        }
        temeraire::DrawSubmission3D badSub { 1U, temeraire::Mat4::identity(), { bad, 3U }, { 0.0F, 1.0F } };
        EXPECT_EQ(temeraire::validateMeshAndTransform(badSub, &nm), temeraire::Status::InvalidArgument);
    }

    // F-004: Multi-segment HDR Rgba16Float read/write and blit.
    std::vector<uint8_t> segA(64U, 0U);
    std::vector<uint8_t> segB(64U, 0U);
    temeraire::MultiRegionSurface hdrSurf {};
    hdrSurf.width        = 4U;
    hdrSurf.height       = 4U;
    hdrSurf.pitchBytes   = 32U;
    hdrSurf.format       = temeraire::PixelFormat::Rgba16Float;
    hdrSurf.segmentCount = 2U;
    hdrSurf.segments[0]  = { segA.data(), static_cast<uint32_t>(segA.size()) };
    hdrSurf.segments[1]  = { segB.data(), static_cast<uint32_t>(segB.size()) };
    ASSERT_EQ(temeraire::validateSurfaceLayout(hdrSurf), temeraire::Status::Ok);
    OwnedTarget hdrSrc;
    ASSERT_TRUE(hdrSrc.init(4U, 4U, 1U));
    hdrSrc.target.clear({ 2.0F, 0.5F, 0.25F, 1.0F });
    EXPECT_EQ(temeraire::blitTargetLinearScaled(hdrSrc.target, hdrSurf), temeraire::Status::Ok);
    uint64_t px64 = 0ULL;
    EXPECT_EQ(temeraire::readSurfacePixel64(hdrSurf, 3U, 3U, &px64), temeraire::Status::Ok);
    const temeraire::LinearRgba hdrDec = temeraire::decodePixelToLinear(static_cast<uint32_t>(px64 & 0xFFFFFFFFULL),
        temeraire::PixelFormat::Rgba16Float, static_cast<uint32_t>(px64 >> 32U));
    EXPECT_NEAR(hdrDec.r, 2.0F, 0.01F);
    EXPECT_NEAR(hdrDec.g, 0.5F, 0.01F);
    uint32_t rejectedWord = 0U;
    EXPECT_EQ(temeraire::readSurfacePixelWord(hdrSurf, 0U, 0U, &rejectedWord), temeraire::Status::InvalidArgument);

    // F-005: CommandList2D copy/move preserves valid edge pointers after source reset/destruction.
    temeraire::CommandList2D movedList {};
    temeraire::CommandList2D copiedList {};
    {
        temeraire::CommandList2D srcList {};
        temeraire::Path2D rect {};
        ASSERT_EQ(rect.addRect(0.0F, 0.0F, 32.0F, 32.0F), temeraire::Status::Ok);
        temeraire::Brush2D red {};
        red.kind  = temeraire::BrushKind::Solid;
        red.solid = { 1.0F, 0.0F, 0.0F, 1.0F };
        ASSERT_EQ(srcList.recordFill(rect, red, temeraire::FillRule::NonZero), temeraire::Status::Ok);
        copiedList = srcList;
        EXPECT_NE(copiedList.commands()[0].edges, srcList.commands()[0].edges);
        srcList.reset();
        movedList = std::move(copiedList);
    }
    OwnedTarget cmdTarget;
    ASSERT_TRUE(cmdTarget.init(64U, 64U, 1U));
    cmdTarget.target.clear({ 0.0F, 0.0F, 0.0F, 1.0F });
    temeraire::DamageTracker cmdDmg {};
    ASSERT_EQ(cmdDmg.reset(64U, 64U), temeraire::Status::Ok);
    cmdDmg.markTileDirty(0U, 0U);
    EXPECT_EQ(temeraire::renderCommandList2D(movedList, cmdTarget.target, cmdDmg), temeraire::Status::Ok);
    EXPECT_NEAR(cmdTarget.resCol[(10U * 64U) + 10U].r, 1.0F, 1.0e-4F);

    // F-006 & F-010: Malformed FrameCommit2D, dimension mismatch, and excessive segmentCount guards.
    temeraire::FrameCommit2D commit {};
    commit.segmentCount = 999U;
    uint64_t totalBytes = 0ULL;
    EXPECT_EQ(temeraire::sumCommitSegments(commit, totalBytes), temeraire::Status::OutOfBounds);
    temeraire::MultiRegionSurface badSurf {};
    badSurf.segmentCount = 999U;
    EXPECT_EQ(badSurf.sumSegments(totalBytes), temeraire::Status::OutOfBounds);
    commit.width                 = 4U;
    commit.height                = 4U;
    commit.pitchBytes            = 0U;
    commit.segmentCount          = 1U;
    commit.segments[0].sizeBytes = 64U;
    EXPECT_EQ(temeraire::validateFrameCommit(commit), temeraire::Status::InvalidArgument);
    commit.pitchBytes      = 16U;
    commit.damage.count    = 1U;
    commit.damage.rects[0] = { 0U, 0U, 64U, 64U };
    EXPECT_EQ(temeraire::validateFrameCommit(commit), temeraire::Status::OutOfBounds);
    temeraire::DamageTracker mismatchDmg {};
    ASSERT_EQ(mismatchDmg.reset(8U, 8U), temeraire::Status::Ok);
    EXPECT_EQ(temeraire::buildAtomicFrameCommit(hdrSurf, mismatchDmg, 1U, commit), temeraire::Status::InvalidArgument);

    // F-009: Inspection pass rejects null triangles with positive count, accepts count == 0.
    EXPECT_EQ(
        temeraire::renderInspectionPass(temeraire::InspectionLayerView { nullptr, 1U, nullptr, 0U }, cmdTarget.target),
        temeraire::Status::InvalidArgument);
    EXPECT_EQ(
        temeraire::renderInspectionPass(temeraire::InspectionLayerView { nullptr, 0U, nullptr, 0U }, cmdTarget.target),
        temeraire::Status::Ok);
}

} // namespace
