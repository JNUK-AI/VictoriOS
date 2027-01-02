#include "temeraire/CommandList2D.hpp"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Convert a signed accumulated winding value into `[0, 1]` coverage under `fillRule`.
/// @param winding Accumulated signed crossing value.
/// @param fillRule Non-zero or even-odd fill rule.
/// @return Analytic pixel coverage clamped to `[0, 1]`.
/// @satisfies TEM-004-03
static float coverageFromWinding(float winding, FillRule fillRule) noexcept
{
    if (fillRule == FillRule::NonZero) {
        return clampLinearUnit(__builtin_fabsf(winding));
    }
    const float absW { __builtin_fabsf(winding) };
    const float modded { __builtin_fmodf(absW, 2.0F) };
    const float tri { (modded > 1.0F) ? (2.0F - modded) : modded };
    return clampLinearUnit(tri);
}

/// @brief Accumulate one edge's horizontal signed-area contribution across one scanline row.
/// @param edge Source directed edge.
/// @param rowY Top coordinate of scanline row.
/// @param tileX0 Left pixel index of `16x16` micro-tile.
/// @param rowWinding Row accumulator of `16` floats updated in place.
/// @satisfies TEM-004-03
static void accumulateEdgeOnRow(const Edge2D& edge, float rowY, float tileX0, float* rowWinding) noexcept
{
    const float yMin { (edge.p0.y < edge.p1.y) ? edge.p0.y : edge.p1.y };
    const float yMax { (edge.p0.y > edge.p1.y) ? edge.p0.y : edge.p1.y };
    const float y0 { (yMin > rowY) ? yMin : rowY };
    const float y1 { (yMax < (rowY + 1.0F)) ? yMax : (rowY + 1.0F) };
    const float dySpan { y1 - y0 };
    if (dySpan <= 1.0e-6F) {
        return;
    }
    const float dir { (edge.p1.y > edge.p0.y) ? dySpan : -dySpan };
    const float edgeDy { edge.p1.y - edge.p0.y };
    const float invDy { (edgeDy * edgeDy <= 1.0e-12F) ? 0.0F : ((edge.p1.x - edge.p0.x) / edgeDy) };
    const float xMid { edge.p0.x + ((((y0 + y1) * 0.5F) - edge.p0.y) * invDy) };
    if (xMid <= tileX0) {
        for (size_t px { 0U }; px < 16U; ++px) {
            rowWinding[px] += dir;
        }
        return;
    }
    const float relX { xMid - tileX0 };
    if (relX >= 16.0F) {
        return;
    }
    const size_t firstPx { static_cast<size_t>(relX) };
    const float frac { relX - static_cast<float>(firstPx) };
    rowWinding[firstPx] += dir * (1.0F - frac);
    for (size_t px { firstPx + 1U }; px < 16U; ++px) {
        rowWinding[px] += dir;
    }
}
/// @brief Implement `rasteriseTile16x16Coverage`.

void rasteriseTile16x16Coverage(const DrawCommand2D& cmd, int32_t tileX0, int32_t tileY0, float* outCoverage) noexcept
{
    if ((outCoverage == nullptr) || ((cmd.edgeCount > 0U) && (cmd.edges == nullptr))) {
        return;
    }
    const size_t edgeCount { cmd.edgeCount };
    const float fx0 { static_cast<float>(tileX0) };
    for (size_t row { 0U }; row < 16U; ++row) {
        const int32_t py { tileY0 + static_cast<int32_t>(row) };
        const bool rowIn { (py >= cmd.scissor.y0) && (py < cmd.scissor.y1) };
        float rowWinding[16] {};
        if (rowIn) {
            const float fy { static_cast<float>(py) };
            for (size_t e { 0U }; e < edgeCount; ++e) {
                accumulateEdgeOnRow(cmd.edges[e], fy, fx0, rowWinding);
            }
        }
        for (size_t col { 0U }; col < 16U; ++col) {
            const int32_t px { tileX0 + static_cast<int32_t>(col) };
            const bool inside { rowIn && (px >= cmd.scissor.x0) && (px < cmd.scissor.x1) };
            outCoverage[(row * 16U) + col] = inside ? coverageFromWinding(rowWinding[col], cmd.fillRule) : 0.0F;
        }
    }
}

} // namespace temeraire
