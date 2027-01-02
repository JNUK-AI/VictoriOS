#pragma once

#include "temeraire/Bounds.hpp"
#include "temeraire/Colour.hpp"
#include "temeraire/DamageTracker.hpp"
#include "temeraire/RenderTarget.hpp"

#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Maximum parallel worker queues permitted in one tile dispatch.
/// @satisfies TEM-009-01
inline constexpr size_t kMaxWorkerQueues { 16U };

/// @brief Active tile execution backend identifier.
/// @satisfies TEM-009-01
enum class BackendKind : uint8_t {
    CpuScalar = 0U, ///< Portable scalar CPU fallback backend.
    CpuSimd4, ///< Four-wide `SSE2` packed CPU backend.
    OpenClAccelerator, ///< Dynamic runtime `OpenCL` 1.2 accelerator backend.
};

/// @brief One coarse `64x64` dirty-tile coordinate assigned to a single worker queue.
/// @satisfies TEM-009-01
struct TileCoord final {
    /// @brief Coarse tile column index.
    uint32_t tx { 0U };
    /// @brief Coarse tile row index.
    uint32_t ty { 0U };
};

/// @brief Disjoint slice of dirty tiles owned exclusively by one worker queue.
/// @satisfies TEM-009-01
struct WorkerTileQueue final {
    /// @brief Number of tiles assigned to this worker.
    size_t count { 0U };
    /// @brief Assigned coarse tile coordinates.
    TileCoord tiles[kMaxTileCount] {};
};

/// @brief Partitioned batch of dirty `64x64` tiles distributed across at most `16` queues.
/// @satisfies TEM-009-01
struct TilePartition final {
    /// @brief Active worker queue count in `[1, 16]`.
    size_t workerCount { 1U };
    /// @brief Total dirty tiles partitioned across all queues.
    size_t totalTiles { 0U };
    /// @brief Per-worker exclusive tile queues.
    WorkerTileQueue queues[kMaxWorkerQueues] {};
};

/// @brief Fault-injection hooks allowing deterministic offline verification of `OpenCL` fallback.
/// @satisfies TEM-009-03
struct OpenClFaultHooks final {
    /// @brief Force `libOpenCL.so` loader failure when true.
    bool failLoadLibrary { false };
    /// @brief Force kernel program build failure when true.
    bool failBuildProgram { false };
    /// @brief Force device buffer allocation failure when true.
    bool failAllocBuffer { false };
    /// @brief Optional injected `OpenCL` 1.2 `ApiTable` pointer for deterministic host verification.
    const void* injectedApiTable { nullptr };
};

/// @brief Lifecycle and resource accounting state for the optional `OpenCL` tile backend.
/// @satisfies TEM-009-03
struct OpenClBackendState final {
    /// @brief Active execution backend selected after initialisation or fallback.
    BackendKind activeBackend { BackendKind::CpuSimd4 };
    /// @brief True when a dynamic `OpenCL` library handle is currently retained.
    bool libraryLoaded { false };
    /// @brief Active context, queue, program, kernel, and buffer handle count.
    uint32_t liveHandles { 0U };
    /// @brief Total handles released during teardown or rollback.
    uint32_t releasedHandles { 0U };
    /// @brief True when last initialisation fell back cleanly to CPU `SIMD`.
    bool fellBackToCpu { false };
    /// @brief Optional opaque pointer to loaded runtime state.
    void* runtimeHandle { nullptr };
};

/// @brief Partition every dirty tile in `damage` strictly disjointly across `workerCount` queues.
/// @param damage Dirty tile bitmap.
/// @param workerCount Requested worker queue count (clamped into `[1, 16]`).
/// @param outPartition Output disjoint partition structure.
/// @return `Status::Ok` on success, otherwise `Status::InvalidArgument`.
/// @satisfies TEM-009-01
[[nodiscard]] inline Status partitionDirtyTiles(
    const DamageTracker& damage, size_t workerCount, TilePartition& outPartition) noexcept
{
    if ((damage.width() == 0U) || (damage.height() == 0U)) {
        return Status::InvalidArgument;
    }
    const size_t clampedWorkers {
        (workerCount == 0U) ? 1U : ((workerCount > kMaxWorkerQueues) ? kMaxWorkerQueues : workerCount)
    };
    outPartition.workerCount = clampedWorkers;
    outPartition.totalTiles  = 0U;
    for (size_t w { 0U }; w < clampedWorkers; ++w) {
        outPartition.queues[w].count = 0U;
    }
    for (uint32_t ty { 0U }; ty < damage.tileRows(); ++ty) {
        for (uint32_t tx { 0U }; tx < damage.tileCols(); ++tx) {
            if (!damage.isTileDirty(tx, ty)) {
                continue;
            }
            const size_t owner { outPartition.totalTiles % clampedWorkers };
            WorkerTileQueue& q { outPartition.queues[owner] };
            if (q.count < kMaxTileCount) {
                q.tiles[q.count] = TileCoord { tx, ty };
                ++q.count;
            }
            ++outPartition.totalTiles;
        }
    }
    return Status::Ok;
}

/// @brief Return whether `outPartition` guarantees every dirty tile has exactly one owning queue.
/// @param partition Partition produced by `partitionDirtyTiles`.
/// @return True when zero duplicate tile coordinates exist across queues.
/// @satisfies TEM-009-01
[[nodiscard]] inline bool verifyPartitionDisjoint(const TilePartition& partition) noexcept
{
    uint8_t seen[kMaxTileCount] {};
    size_t counted { 0U };
    for (size_t w { 0U }; w < partition.workerCount; ++w) {
        if (w >= kMaxWorkerQueues) {
            return false;
        }
        const WorkerTileQueue& q { partition.queues[w] };
        if (q.count > kMaxTileCount) {
            return false;
        }
        for (size_t i { 0U }; i < q.count; ++i) {
            const TileCoord& c { q.tiles[i] };
            if ((c.tx >= kMaxTileCols) || (c.ty >= kMaxTileRows)) {
                return false;
            }
            const size_t idx { (static_cast<size_t>(c.ty) * static_cast<size_t>(kMaxTileCols))
                + static_cast<size_t>(c.tx) };
            if (seen[idx] != 0U) {
                return false;
            }
            seen[idx] = 1U;
            ++counted;
        }
    }
    return counted == partition.totalTiles;
}

/// @brief Shade one linear premultiplied `src` span over `dst` using the portable scalar path.
/// @param dst Destination linear pixel array.
/// @param src Solid premultiplied source pixel.
/// @param count Number of pixels in `dst`.
/// @satisfies TEM-009-02
void shadeSpanScalar(LinearRgba* dst, const LinearRgba& src, size_t count) noexcept;

/// @brief Shade one linear premultiplied `src` span over `dst` using `4`-wide `SSE2` when available.
/// @param dst Destination linear pixel array.
/// @param src Solid premultiplied source pixel.
/// @param count Number of pixels in `dst`.
/// @satisfies TEM-009-02
void shadeSpanSimd4(LinearRgba* dst, const LinearRgba& src, size_t count) noexcept;

/// @brief Execute a solid premultiplied blend across all dirty tiles using `partition`.
/// @param target Bound render target.
/// @param partition Disjoint tile partition.
/// @param src Premultiplied linear source colour.
/// @param useSimd Use `4`-wide `SIMD` path when true, scalar reference otherwise.
/// @return `Status::Ok` on success, otherwise `Status::InvalidState`.
/// @satisfies TEM-009-02
[[nodiscard]] Status executeSolidBlendTiles(
    RenderTarget& target, const TilePartition& partition, const LinearRgba& src, bool useSimd) noexcept;

/// @brief Initialise the dynamic `OpenCL` 1.2 tile backend or fall back cleanly to CPU `SIMD`.
/// @param state Backend state struct updated with handle counts and fallback status.
/// @param customLibPath Optional explicit `libOpenCL.so` path.
/// @param hooks Fault-injection hooks for offline rollback testing.
/// @return `Status::Ok` when accelerator ready or fallback succeeded cleanly.
/// @satisfies TEM-009-03
[[nodiscard]] Status initialiseOpenClTileBackend(
    OpenClBackendState& state, const char* customLibPath, const OpenClFaultHooks& hooks) noexcept;

/// @brief Release every `OpenCL` kernel, program, buffer, queue, context, and library handle.
/// @param state Backend state to tear down idempotently.
/// @satisfies TEM-009-03
void releaseOpenClTileBackend(OpenClBackendState& state) noexcept;

/// @brief Execute dirty tile blending through `OpenCL` when ready or CPU `SIMD` fallback otherwise.
/// @param state Initialised backend state.
/// @param target Bound render target.
/// @param partition Disjoint dirty-tile partition.
/// @param src Premultiplied source colour.
/// @return `Status::Ok` on success, otherwise error status.
/// @satisfies TEM-009-03
[[nodiscard]] Status executeOpenClWithFallback(const OpenClBackendState& state, RenderTarget& target,
    const TilePartition& partition, const LinearRgba& src) noexcept;

} // namespace temeraire
