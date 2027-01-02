#include "temeraire/TileExecutor.hpp"

#include <stddef.h>
#include <stdint.h>

#if defined(__SSE2__) && !defined(__ESBMC__)
#include <emmintrin.h>
#endif

namespace temeraire {
/// @brief Implement `shadeSpanScalar`.

void shadeSpanScalar(LinearRgba* dst, const LinearRgba& src, size_t count) noexcept
{
    if (dst == nullptr) {
        return;
    }
    const float srcA { clampLinearUnit(src.a) };
    const float invA { 1.0F - srcA };
    for (size_t i { 0U }; i < count; ++i) {
        dst[i].r = src.r + (dst[i].r * invA);
        dst[i].g = src.g + (dst[i].g * invA);
        dst[i].b = src.b + (dst[i].b * invA);
        dst[i].a = srcA + (dst[i].a * invA);
    }
}
/// @brief Implement `shadeSpanSimd4`.

void shadeSpanSimd4(LinearRgba* dst, const LinearRgba& src, size_t count) noexcept
{
    if (dst == nullptr) {
        return;
    }
#if defined(__SSE2__) && !defined(__ESBMC__)
    const float srcA { clampLinearUnit(src.a) };
    const float invA { 1.0F - srcA };
    const __m128 srcVec { _mm_set_ps(srcA, src.b, src.g, src.r) };
    const __m128 invVec { _mm_set1_ps(invA) };
    for (size_t i { 0U }; i < count; ++i) {
        float raw[4] { dst[i].r, dst[i].g, dst[i].b, dst[i].a };
        const __m128 dVec { _mm_loadu_ps(raw) };
        const __m128 outVec { _mm_add_ps(srcVec, _mm_mul_ps(dVec, invVec)) };
        _mm_storeu_ps(raw, outVec);
        dst[i] = LinearRgba { raw[0], raw[1], raw[2], raw[3] };
    }
#else
    shadeSpanScalar(dst, src, count);
#endif
}

/// @brief Blend one coarse `64x64` tile into `target`'s resolved colour buffer.
/// @param target Bound render target.
/// @param coord Tile column and row coordinate.
/// @param src Premultiplied source pixel.
/// @param useSimd True for `4`-wide `SSE2` path.
/// @satisfies TEM-009-02
static void blendOneTile(RenderTarget& target, const TileCoord& coord, const LinearRgba& src, bool useSimd) noexcept
{
    const uint32_t x0 { coord.tx * kTileSize };
    const uint32_t y0 { coord.ty * kTileSize };
    if ((x0 >= target.width()) || (y0 >= target.height())) {
        return;
    }
    const uint32_t x1 { ((x0 + kTileSize) > target.width()) ? target.width() : (x0 + kTileSize) };
    const uint32_t y1 { ((y0 + kTileSize) > target.height()) ? target.height() : (y0 + kTileSize) };
    const size_t span { static_cast<size_t>(x1 - x0) };
    for (uint32_t y { y0 }; y < y1; ++y) {
        LinearRgba* rowPtr { target.arena().resolvedColour
            + (static_cast<size_t>(y) * static_cast<size_t>(target.width())) + static_cast<size_t>(x0) };
        if (useSimd) {
            shadeSpanSimd4(rowPtr, src, span);
        } else {
            shadeSpanScalar(rowPtr, src, span);
        }
    }
}
/// @brief Implement `executeSolidBlendTiles`.

Status executeSolidBlendTiles(
    RenderTarget& target, const TilePartition& partition, const LinearRgba& src, bool useSimd) noexcept
{
    if (!target.isBound()) {
        return Status::InvalidState;
    }
    for (size_t w { 0U }; w < partition.workerCount; ++w) {
        if (w >= kMaxWorkerQueues) {
            break;
        }
        const WorkerTileQueue& q { partition.queues[w] };
        for (size_t i { 0U }; i < q.count; ++i) {
            if (i >= kMaxTileCount) {
                break;
            }
            blendOneTile(target, q.tiles[i], src, useSimd);
        }
    }
    return Status::Ok;
}

} // namespace temeraire
