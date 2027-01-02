#include "temeraire/TileExecutor.hpp"

#include <stddef.h>
#include <stdint.h>

#if defined(__SSE2__) && !defined(__ESBMC__)
#include <emmintrin.h>
#endif

#if !defined(__ESBMC__)
#include <thread>
#endif

namespace temeraire {

static_assert(sizeof(LinearRgba) == (4U * sizeof(float)), "LinearRgba must stay tightly packed for SSE2");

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
    size_t i { 0U };
    for (; (i + 4U) <= count; i += 4U) {
        const __m128 d0 { _mm_loadu_ps(&dst[i].r) };
        const __m128 d1 { _mm_loadu_ps(&dst[i + 1U].r) };
        const __m128 d2 { _mm_loadu_ps(&dst[i + 2U].r) };
        const __m128 d3 { _mm_loadu_ps(&dst[i + 3U].r) };
        _mm_storeu_ps(&dst[i].r, _mm_add_ps(srcVec, _mm_mul_ps(d0, invVec)));
        _mm_storeu_ps(&dst[i + 1U].r, _mm_add_ps(srcVec, _mm_mul_ps(d1, invVec)));
        _mm_storeu_ps(&dst[i + 2U].r, _mm_add_ps(srcVec, _mm_mul_ps(d2, invVec)));
        _mm_storeu_ps(&dst[i + 3U].r, _mm_add_ps(srcVec, _mm_mul_ps(d3, invVec)));
    }
    for (; i < count; ++i) {
        const __m128 dVec { _mm_loadu_ps(&dst[i].r) };
        _mm_storeu_ps(&dst[i].r, _mm_add_ps(srcVec, _mm_mul_ps(dVec, invVec)));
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

/// @brief Blend every dirty tile assigned to one worker queue slice.
/// @param target Bound render target.
/// @param partition Compact disjoint tile partition.
/// @param workerIdx Slice index in `[0, workerCount)`.
/// @param src Premultiplied source colour.
/// @param useSimd True for `4`-wide `SSE2` path.
/// @satisfies TEM-009-02
static void runWorkerQueue(RenderTarget& target, const TilePartition& partition, size_t workerIdx,
    const LinearRgba& src, bool useSimd) noexcept
{
    if (workerIdx >= kMaxWorkerQueues) {
        return;
    }
    const WorkerTileQueue& q { partition.queues[workerIdx] };
    if ((q.offset > kMaxTileCount) || (q.count > (kMaxTileCount - q.offset))) {
        return;
    }
    for (size_t i { 0U }; i < q.count; ++i) {
        const size_t idx { q.offset + i };
        if (idx >= kMaxTileCount) {
            break;
        }
        blendOneTile(target, partition.tiles[idx], src, useSimd);
    }
}

/// @brief Implement `executeSolidBlendTiles`.
Status executeSolidBlendTiles(
    RenderTarget& target, const TilePartition& partition, const LinearRgba& src, bool useSimd) noexcept
{
    if (!target.isBound()) {
        return Status::InvalidState;
    }
    const size_t workers { (partition.workerCount > kMaxWorkerQueues) ? kMaxWorkerQueues : partition.workerCount };
    if (workers == 0U) {
        return Status::Ok;
    }
#if !defined(__ESBMC__)
    if ((workers > 1U) && (partition.totalTiles >= 16U)) {
        std::thread threads[kMaxWorkerQueues - 1U] {};
        size_t spawned { 0U };
        for (size_t w { 1U }; w < workers; ++w) {
            try {
                threads[spawned] = std::thread(
                    [&target, &partition, w, src, useSimd]() { runWorkerQueue(target, partition, w, src, useSimd); });
                ++spawned;
            } catch (...) {
                runWorkerQueue(target, partition, w, src, useSimd);
            }
        }
        runWorkerQueue(target, partition, 0U, src, useSimd);
        for (size_t t { 0U }; t < spawned; ++t) {
            if (threads[t].joinable()) {
                threads[t].join();
            }
        }
        target.markResolvedValid();
        return Status::Ok;
    }
#endif
    for (size_t w { 0U }; w < workers; ++w) {
        runWorkerQueue(target, partition, w, src, useSimd);
    }
    target.markResolvedValid();
    return Status::Ok;
}

} // namespace temeraire
