// clang-format off
// @esbmc-sources: userspace/libs/temeraire/src/Stroke2D.cpp userspace/libs/temeraire/src/GlyphTriangulator.cpp userspace/libs/temeraire/src/WindingRaster2D.cpp userspace/libs/temeraire/src/TileCompositor2D.cpp userspace/libs/temeraire/src/ColourLut.cpp
// @esbmc-extra-flags: --unwind 6
// clang-format on
#include "temeraire/Brush2D.hpp"
#include "temeraire/CommandList2D.hpp"
#include "temeraire/Glyph2D.hpp"
#include "temeraire/Path2D.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned int __VERIFIER_nondet_uint();

static temeraire::Path2D g_path;
static temeraire::CommandList2D g_list;
static temeraire::CommandList2D g_copy;

int main()
{
    g_path.clear();
    assert(g_path.moveTo(1.0F, 1.0F) == temeraire::Status::Ok);
    assert(g_path.lineTo(1.0F, 1.0F) == temeraire::Status::Ok);

    temeraire::StrokeStyle badStyle {};
    badStyle.width = 0.0F;
    assert(temeraire::expandStrokePath(g_path, badStyle, g_path) == temeraire::Status::InvalidArgument);
    temeraire::StrokeStyle okStyle {};
    okStyle.width = 2.0F;
    assert(temeraire::expandStrokePath(g_path, okStyle, g_path) == temeraire::Status::Ok);

    const uint32_t badContours = (__VERIFIER_nondet_uint() % 4U) + 9U;
    temeraire::GlyphOutline badGlyph {};
    badGlyph.contourCount = badContours;
    assert(temeraire::validateGlyphOutline(badGlyph) == temeraire::Status::InvalidArgument);
    assert(temeraire::triangulateGlyphContours(badGlyph, nullptr, 0U, nullptr) == temeraire::Status::InvalidArgument);

    g_list.reset();
    assert(g_list.pushState() == temeraire::Status::Ok);
    assert(g_list.popState() == temeraire::Status::Ok);
    assert(g_list.popState() == temeraire::Status::InvalidState);

    temeraire::Brush2D brush {};
    brush.kind                          = temeraire::BrushKind::Solid;
    brush.solid                         = temeraire::LinearRgba { 0.5F, 0.25F, 0.75F, 1.0F };
    const temeraire::LinearRgba sampled = temeraire::evaluateBrush2D(brush, 1.0F, 1.0F);
    assert(sampled.a == 1.0F);

    temeraire::Path2D rect {};
    assert(rect.addRect(0.0F, 0.0F, 16.0F, 16.0F) == temeraire::Status::Ok);
    assert(g_list.recordFill(rect, brush, temeraire::FillRule::NonZero) == temeraire::Status::Ok);
    g_copy = g_list;
    assert(g_copy.commandCount() == 1U);
    assert(g_copy.commands()[0].edges != g_list.commands()[0].edges);
    g_list.reset();
    assert(g_copy.commands()[0].edgeCount > 0U);

    temeraire::DrawCommand2D emptyCmd {};
    temeraire::rasteriseTile16x16Coverage(emptyCmd, 0, 0, nullptr);

    temeraire::RenderTarget unbound {};
    temeraire::DamageTracker dmg {};
    assert(temeraire::renderCommandList2D(g_list, unbound, dmg) == temeraire::Status::InvalidState);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
