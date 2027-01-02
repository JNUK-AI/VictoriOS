#include "temeraire/TileExecutor.hpp"

#include "opencl/Loader.hpp"

#if __has_include("TemeraireEmbeddedKernels.hpp")
#include "TemeraireEmbeddedKernels.hpp"
#endif

#include <atomic>
#include <cstring>
#include <optional>
#include <stddef.h>
#include <stdint.h>
#include <string_view>
#include <vector>

namespace temeraire {

/// @brief Bounded `OpenCL` 1.2 tile runtime owning batched buffers and lazy staging memory.
/// @satisfies TEM-009-03
class OpenClTileRuntime final {
public:
    /// @brief Maximum concurrently active `OpenCL` tile runtime slots.
    static constexpr size_t kMaxSlots { 8U };
    /// @brief Maximum dirty `64x64` tiles packed into one asynchronous device batch.
    static constexpr size_t kBatchTiles { 16U };
    /// @brief Pixel count inside one `64x64` coarse tile.
    static constexpr size_t kTilePixels { static_cast<size_t>(kTileSize) * static_cast<size_t>(kTileSize) };

    /// @brief Construct an empty runtime slot with zero static staging footprint.
    OpenClTileRuntime() noexcept = default;

    /// @brief Destroy the runtime slot, releasing any retained `OpenCL` handles.
    ~OpenClTileRuntime() noexcept
    {
        releaseAll();
    }

    /// @brief Deleted copy constructor (owns unique `OpenCL` handles).
    OpenClTileRuntime(const OpenClTileRuntime&) = delete;
    /// @brief Deleted copy assignment operator (owns unique `OpenCL` handles).
    OpenClTileRuntime& operator=(const OpenClTileRuntime&) = delete;
    /// @brief Deleted move constructor (stored in fixed slot pool).
    OpenClTileRuntime(OpenClTileRuntime&&) = delete;
    /// @brief Deleted move assignment operator (stored in fixed slot pool).
    OpenClTileRuntime& operator=(OpenClTileRuntime&&) = delete;

    /// @brief Acquire an unused runtime slot from the bounded static pool.
    /// @return Pointer to reserved slot, or `nullptr` when all slots are busy.
    [[nodiscard]] static OpenClTileRuntime* acquireSlot() noexcept
    {
        OpenClTileRuntime* pool { slotPool() };
        for (size_t i { 0U }; i < kMaxSlots; ++i) {
            bool expected { false };
            if (pool[i].m_inUse.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
                return &pool[i];
            }
        }
        return nullptr;
    }

    /// @brief Release a previously acquired runtime slot back into the static pool.
    /// @param runtime Slot pointer returned by `acquireSlot`.
    static void releaseSlot(const OpenClTileRuntime* runtime) noexcept
    {
        OpenClTileRuntime* pool { slotPool() };
        for (size_t i { 0U }; i < kMaxSlots; ++i) {
            if (&pool[i] == runtime) {
                pool[i].m_inUse.store(false, std::memory_order_release);
                return;
            }
        }
    }

    /// @brief Initialise all seven `OpenCL` 1.2 resources or roll back completely on error.
    /// @param state Backend lifecycle accounting struct.
    /// @param customLibPath Optional explicit `libOpenCL.so` path.
    /// @param hooks Fault-injection and injected `ApiTable` hooks.
    /// @return True when all seven handles are live and ready for batched kernel dispatch.
    [[nodiscard]] bool initialise(
        OpenClBackendState& state, const char* customLibPath, const OpenClFaultHooks& hooks) noexcept
    {
        if (hooks.failLoadLibrary || (!attachApi(customLibPath, hooks))) {
            return false;
        }
        state.libraryLoaded = true;
        state.liveHandles   = 1U;
        if (!createContextAndQueue(state)) {
            return false;
        }
        if (hooks.failBuildProgram || (!createProgramAndKernel(state))) {
            return false;
        }
        if (hooks.failAllocBuffer || (!createBuffers(state))) {
            return false;
        }
        state.fellBackToCpu = false;
        state.activeBackend = BackendKind::OpenClAccelerator;
        state.runtimeHandle = this;
        return true;
    }

    /// @brief Compact point-free helper returning `releaseBuffers` + `releaseProgramAndKernel` +
    /// `releaseContextAndQueue`.
    /// @param outReleased Optional count of released handles.
    void releaseAll(uint32_t* outReleased = nullptr) noexcept
    {
        uint32_t released { 0U };
        if (m_api != nullptr) {
            released += releaseDeviceObjects();
        }
        if (m_lib.has_value() || m_usingInjected) {
            ++released;
        }
        m_stage.clear();
        m_stage.shrink_to_fit();
        m_lib.reset();
        m_api           = nullptr;
        m_device        = nullptr;
        m_usingInjected = false;
        if (outReleased != nullptr) {
            *outReleased = released;
        }
    }

    /// @brief Compact descriptor passed to `flushBatch` keeping parameter count bounded.
    /// @satisfies TEM-009-03
    struct BatchState final {
        TileRect rects[kBatchTiles] {}; ///< Clamped tile rectangles.
        size_t offsets[kBatchTiles] {}; ///< Pixel offsets inside `m_stage`.
        size_t count { 0U }; ///< Active tile count in batch.
        size_t pixels { 0U }; ///< Active pixel count in batch.
        bool gpuHealthy { true }; ///< Device health latch flipped on first runtime error.
    };

    /// @brief Dispatch batched `temeraire_shade_tile2d` calls across dirty tiles with CPU fallback.
    /// @param target Bound render target.
    /// @param partition Compact disjoint dirty-tile partition.
    /// @param src Solid premultiplied linear source colour.
    /// @return `Status::Ok` on completion.
    [[nodiscard]] Status executeTiles(
        RenderTarget& target, const TilePartition& partition, const LinearRgba& src) noexcept
    {
        if ((m_api == nullptr) || m_stage.empty()) {
            return executeSolidBlendTiles(target, partition, src, true);
        }
        BatchState batch {};
        const size_t workers { (partition.workerCount > kMaxWorkerQueues) ? kMaxWorkerQueues : partition.workerCount };
        for (size_t w { 0U }; w < workers; ++w) {
            const WorkerTileQueue& q { partition.queues[w] };
            if ((q.offset > kMaxTileCount) || (q.count > (kMaxTileCount - q.offset))) {
                continue;
            }
            for (size_t i { 0U }; i < q.count; ++i) {
                const size_t idx { q.offset + i };
                if (idx >= kMaxTileCount) {
                    break;
                }
                TileRect rect {};
                if (!computeTileRect(target, partition.tiles[idx], rect)) {
                    continue;
                }
                batch.rects[batch.count]   = rect;
                batch.offsets[batch.count] = batch.pixels;
                batch.pixels += static_cast<size_t>(rect.width) * static_cast<size_t>(rect.height);
                ++batch.count;
                if (batch.count == kBatchTiles) {
                    flushBatch(target, batch, src);
                }
            }
        }
        if (batch.count > 0U) {
            flushBatch(target, batch, src);
        }
        target.markResolvedValid();
        return Status::Ok;
    }

    /// @brief Resolve `MSAA` picking IDs on device using `temeraire_resolve_pick` or CPU fallback.
    /// @param target Full-frame bound render target.
    /// @return `Status::Ok` on completion.
    [[nodiscard]] Status resolvePick(RenderTarget& target) noexcept
    {
        if ((m_api == nullptr) || target.isTileScratch()) {
            target.resolve();
            return Status::Ok;
        }
        const uint32_t pixels { target.width() * target.height() };
        const uint32_t samples { target.samples() };
        const size_t totalSamples { static_cast<size_t>(pixels) * static_cast<size_t>(samples) };
        opencl::ClInt err { opencl::clSuccess };
        opencl::ClKernel kern { m_api->createKernel(m_program, "temeraire_resolve_pick", &err) };
        if ((err != opencl::clSuccess) || (kern == nullptr)) {
            target.resolve();
            return Status::Ok;
        }
        const bool ok { dispatchResolvePick(target, kern, pixels, samples, totalSamples) };
        static_cast<void>(m_api->releaseKernel(kern));
        if (!ok) {
            target.resolve();
        }
        return Status::Ok;
    }

    /// @brief Encode one `64x64` resolved tile to packed `RGBA8` via `temeraire_encode_srgb` or CPU fallback.
    /// @param target Bound render target.
    /// @param tile Coarse tile coordinate.
    /// @param outRgba8 Destination packed `RGBA8` buffer.
    /// @param outCapacity Capacity of `outRgba8` in pixels.
    /// @return `Status::Ok` on success, otherwise `Status::OutOfBounds`.
    [[nodiscard]] Status encodeSrgbTile(
        const RenderTarget& target, const TileCoord& tile, uint32_t* outRgba8, size_t outCapacity) noexcept
    {
        TileRect rect {};
        if (!computeTileRect(target, tile, rect)) {
            return Status::Ok;
        }
        const size_t pixelCount { static_cast<size_t>(rect.width) * static_cast<size_t>(rect.height) };
        if ((outRgba8 == nullptr) || (outCapacity < pixelCount)) {
            return Status::OutOfBounds;
        }
        if ((m_api == nullptr) || m_stage.empty()) {
            encodeSrgbTileCpu(target, rect, outRgba8);
            return Status::Ok;
        }
        opencl::ClInt err { opencl::clSuccess };
        opencl::ClKernel kern { m_api->createKernel(m_program, "temeraire_encode_srgb", &err) };
        const bool ok { (err == opencl::clSuccess) && (kern != nullptr)
            && dispatchEncodeSrgb(target, rect, kern, outRgba8, pixelCount) };
        if (kern != nullptr) {
            static_cast<void>(m_api->releaseKernel(kern));
        }
        if (!ok) {
            encodeSrgbTileCpu(target, rect, outRgba8);
        }
        return Status::Ok;
    }

    /// @brief Encode one tile to packed `RGBA8` words using the CPU `sRGB` LUT fallback.
    /// @param target Bound render target.
    /// @param tile Coarse tile coordinate.
    /// @param outRgba8 Output packed `RGBA8` buffer.
    /// @param outCapacity Capacity of `outRgba8` in pixels.
    /// @return `Status::Ok` on success, otherwise `Status::OutOfBounds`.
    [[nodiscard]] static Status encodeSrgbFallback(
        const RenderTarget& target, const TileCoord& tile, uint32_t* outRgba8, size_t outCapacity) noexcept
    {
        TileRect rect {};
        if (!computeTileRect(target, tile, rect)) {
            return Status::Ok;
        }
        const size_t pixels { static_cast<size_t>(rect.width) * static_cast<size_t>(rect.height) };
        if ((outRgba8 == nullptr) || (outCapacity < pixels)) {
            return Status::OutOfBounds;
        }
        encodeSrgbTileCpu(target, rect, outRgba8);
        return Status::Ok;
    }

private:
    /// @brief Temporary device memory handles used while resolving `MSAA` pick IDs.
    /// @satisfies TEM-009-03
    struct ResolvePickBuffers final {
        opencl::ClMem dBuf { nullptr }; ///< Multisample depth buffer handle.
        opencl::ClMem cBuf { nullptr }; ///< Multisample colour buffer handle.
        opencl::ClMem pBuf { nullptr }; ///< Multisample entity-ID buffer handle.
        opencl::ClMem outBuf { nullptr }; ///< Output resolved entity-ID buffer handle.
        bool ownsOut { false }; ///< True when `outBuf` is not `m_wordBuf`.
    };

    /// @brief Return function-local static storage for the bounded runtime slot pool. @return Pool pointer.
    [[nodiscard]] static OpenClTileRuntime* slotPool() noexcept
    {
        static OpenClTileRuntime pool[kMaxSlots] {};
        return pool;
    }

#if !__has_include("TemeraireEmbeddedKernels.hpp")
    /// @brief Standalone fallback literal matching `kernels/generic/TemeraireTiles.cl`.
    static constexpr char kFallbackCl[] = R"TEM_CL_FALLBACK(
static float temeraire_clamp_unit(float v) { return (isnan(v) || isinf(v) || (v < 0.0f)) ? 0.0f : ((v > 1.0f) ? 1.0f : v); }
static uchar temeraire_linear_to_srgb8(float linear) {
    float c = temeraire_clamp_unit(linear);
    float enc = (c <= 0.0031308f) ? (c * 12.92f) : ((1.055f * pow(c, 1.0f / 2.4f)) - 0.055f);
    float s = (temeraire_clamp_unit(enc) * 255.0f) + 0.5f;
    return (s >= 255.0f) ? (uchar)255 : (uchar)s;
}
__kernel void temeraire_shade_tile2d(__global float4* dst, float4 src, uint count) {
    uint idx = get_global_id(0); if (idx >= count) { return; }
    float srcA = temeraire_clamp_unit(src.w); float invA = 1.0f - srcA; float4 cur = dst[idx];
    dst[idx] = (float4)(src.x + (cur.x * invA), src.y + (cur.y * invA), src.z + (cur.z * invA), srcA + (cur.w * invA));
}
__kernel void temeraire_resolve_pick(__global const float* d, __global const float4* c,
    __global const uint* pid, __global uint* out, uint samples, uint pixelCount) {
    uint p = get_global_id(0); if (p >= pixelCount) { return; }
    uint base = p * samples; float bestD = -1.0f; uint bestId = 0u;
    for (uint s = 0u; s < samples; ++s) {
        uint idx = base + s;
        if ((pid[idx] != 0u) && (c[idx].w > 0.0f) && (d[idx] > bestD)) { bestD = d[idx]; bestId = pid[idx]; }
    }
    out[p] = bestId;
}
__kernel void temeraire_encode_srgb(__global const float4* src, __global uint* dst, uint pixelCount) {
    uint p = get_global_id(0); if (p >= pixelCount) { return; }
    float4 c = src[p];
    dst[p] = ((uint)((temeraire_clamp_unit(c.w) * 255.0f) + 0.5f) << 24u)
        | ((uint)temeraire_linear_to_srgb8(c.z) << 16u) | ((uint)temeraire_linear_to_srgb8(c.y) << 8u)
        | (uint)temeraire_linear_to_srgb8(c.x);
}
)TEM_CL_FALLBACK";
#endif

    /// @brief Return portable `OpenCL` 1.2 tile kernel source literal. @return Kernel source string.
    [[nodiscard]] static const char* kernelSource() noexcept
    {
#if __has_include("TemeraireEmbeddedKernels.hpp")
        return detail::kTemeraireTilesCl;
#else
        return kFallbackCl;
#endif
    }

    /// @brief Return true when discovery and queue pointers exist. @param api API table. @return Availability flag.
    [[nodiscard]] static bool hasDiscoveryEntries(const opencl::ApiTable* api) noexcept
    {
        return (api->getPlatformIDs != nullptr) && (api->getDeviceIDs != nullptr) && (api->createContext != nullptr)
            && (api->releaseContext != nullptr) && (api->createCommandQueue != nullptr)
            && (api->releaseCommandQueue != nullptr);
    }

    /// @brief Return true when kernel dispatch pointers exist. @param api API table. @return Availability flag.
    [[nodiscard]] static bool hasKernelEntries(const opencl::ApiTable* api) noexcept
    {
        const bool prog { (api->createProgramWithSource != nullptr) && (api->buildProgram != nullptr)
            && (api->releaseProgram != nullptr) };
        const bool kern { (api->createKernel != nullptr) && (api->releaseKernel != nullptr)
            && (api->setKernelArg != nullptr) };
        const bool mem { (api->createBuffer != nullptr) && (api->releaseMemObject != nullptr)
            && (api->enqueueWriteBuffer != nullptr) && (api->enqueueReadBuffer != nullptr) };
        const bool run { (api->enqueueNDRangeKernel != nullptr) && (api->finish != nullptr) };
        return prog && kern && mem && run;
    }

    /// @brief Validate required `OpenCL` 1.2 entries. @param api Candidate table. @return True when complete.
    [[nodiscard]] static bool hasRequiredEntries(const opencl::ApiTable* api) noexcept
    {
        return (api != nullptr) && hasDiscoveryEntries(api) && hasKernelEntries(api);
    }

    /// @brief Attach API table or library. @param customLibPath Optional path. @param hooks Fault hooks. @return True.
    [[nodiscard]] bool attachApi(const char* customLibPath, const OpenClFaultHooks& hooks) noexcept
    {
        if (hooks.injectedApiTable != nullptr) {
            const opencl::ApiTable* api { static_cast<const opencl::ApiTable*>(hooks.injectedApiTable) };
            if (!hasRequiredEntries(api)) {
                return false;
            }
            m_api           = api;
            m_usingInjected = true;
            return discoverDevice();
        }
        const std::string_view path { (customLibPath != nullptr) ? std::string_view { customLibPath }
                                                                 : std::string_view {} };
        std::expected<opencl::Library, compute::ErrorCode> loaded { opencl::Library::load(path) };
        if (!loaded.has_value()) {
            return false;
        }
        m_lib.emplace(std::move(loaded.value()));
        m_api = &m_lib->api();
        return hasRequiredEntries(m_api) && discoverDevice();
    }

    /// @brief Select the first available GPU or general `OpenCL` device handle. @return True when found.
    [[nodiscard]] bool discoverDevice() noexcept
    {
        opencl::ClPlatformId platform { nullptr };
        opencl::ClUInt platCount { 0U };
        if ((m_api->getPlatformIDs(1U, &platform, &platCount) != opencl::clSuccess) || (platCount == 0U)) {
            return false;
        }
        opencl::ClUInt devCount { 0U };
        if ((m_api->getDeviceIDs(platform, opencl::clDeviceTypeGpu, 1U, &m_device, &devCount) == opencl::clSuccess)
            && (devCount > 0U) && (m_device != nullptr)) {
            return true;
        }
        return (m_api->getDeviceIDs(platform, opencl::clDeviceTypeAll, 1U, &m_device, &devCount) == opencl::clSuccess)
            && (devCount > 0U) && (m_device != nullptr);
    }

    /// @brief Create context and queue. @param state Backend accounting. @return True on success.
    [[nodiscard]] bool createContextAndQueue(OpenClBackendState& state) noexcept
    {
        opencl::ClInt err { opencl::clSuccess };
        m_context = m_api->createContext(nullptr, 1U, &m_device, nullptr, nullptr, &err);
        if ((err != opencl::clSuccess) || (m_context == nullptr)) {
            return false;
        }
        state.liveHandles = 2U;
        m_queue           = m_api->createCommandQueue(m_context, m_device, 0ULL, &err);
        if ((err != opencl::clSuccess) || (m_queue == nullptr)) {
            return false;
        }
        state.liveHandles = 3U;
        return true;
    }

    /// @brief Compile program and kernel. @param state Backend accounting. @return True on success.
    [[nodiscard]] bool createProgramAndKernel(OpenClBackendState& state) noexcept
    {
        const char* src { kernelSource() };
        const size_t srcLen { std::string_view { src }.size() };
        opencl::ClInt err { opencl::clSuccess };
        m_program = m_api->createProgramWithSource(m_context, 1U, &src, &srcLen, &err);
        if ((err != opencl::clSuccess) || (m_program == nullptr)) {
            return false;
        }
        state.liveHandles = 4U;
        if (m_api->buildProgram(m_program, 1U, &m_device, nullptr, nullptr, nullptr) != opencl::clSuccess) {
            return false;
        }
        m_kernel = m_api->createKernel(m_program, "temeraire_shade_tile2d", &err);
        if ((err != opencl::clSuccess) || (m_kernel == nullptr)) {
            return false;
        }
        state.liveHandles = 5U;
        return true;
    }

    /// @brief Allocate buffers and staging. @param state Backend accounting. @return True on success.
    [[nodiscard]] bool createBuffers(OpenClBackendState& state) noexcept
    {
        constexpr size_t kBatchPixels { kBatchTiles * kTilePixels };
        opencl::ClInt err { opencl::clSuccess };
        m_colourBuf
            = m_api->createBuffer(m_context, opencl::clMemReadWrite, kBatchPixels * sizeof(LinearRgba), nullptr, &err);
        if ((err != opencl::clSuccess) || (m_colourBuf == nullptr)) {
            return false;
        }
        state.liveHandles = 6U;
        m_wordBuf
            = m_api->createBuffer(m_context, opencl::clMemReadWrite, kTilePixels * sizeof(uint32_t), nullptr, &err);
        if ((err != opencl::clSuccess) || (m_wordBuf == nullptr)) {
            return false;
        }
        state.liveHandles = 7U;
        try {
            m_stage.assign(kBatchPixels, LinearRgba {});
        } catch (...) {
            return false;
        }
        return !m_stage.empty();
    }

    /// @brief Release one handle. @param handle Handle slot. @param fn Release call. @param count Release count.
    template <typename Handle, typename ReleaseFn>
    static void releaseHandle(Handle& handle, ReleaseFn fn, uint32_t& count) noexcept
    {
        if (handle != nullptr) {
            if (fn(handle) == opencl::clSuccess) {
                ++count;
            }
            handle = nullptr;
        }
    }

    /// @brief Release all device objects in reverse creation order. @return Released handle count.
    [[nodiscard]] uint32_t releaseDeviceObjects() noexcept
    {
        uint32_t count { 0U };
        releaseHandle(m_wordBuf, m_api->releaseMemObject, count);
        releaseHandle(m_colourBuf, m_api->releaseMemObject, count);
        releaseHandle(m_kernel, m_api->releaseKernel, count);
        releaseHandle(m_program, m_api->releaseProgram, count);
        releaseHandle(m_queue, m_api->releaseCommandQueue, count);
        releaseHandle(m_context, m_api->releaseContext, count);
        return count;
    }

    /// @brief Compute clamped tile rectangle. @param target Target. @param coord Coord. @param outRect Output. @return
    /// Hit.
    [[nodiscard]] static bool computeTileRect(
        const RenderTarget& target, const TileCoord& coord, TileRect& outRect) noexcept
    {
        const uint32_t x0 { coord.tx * kTileSize };
        const uint32_t y0 { coord.ty * kTileSize };
        if ((x0 >= target.width()) || (y0 >= target.height())) {
            return false;
        }
        const uint32_t x1 { ((x0 + kTileSize) > target.width()) ? target.width() : (x0 + kTileSize) };
        const uint32_t y1 { ((y0 + kTileSize) > target.height()) ? target.height() : (y0 + kTileSize) };
        outRect = TileRect { x0, y0, x1 - x0, y1 - y0 };
        return true;
    }

    /// @brief Copy tile to or from staging. @param target Target. @param rect Rect. @param stageOffset Offset. @param
    /// toStage Direction.
    void transferTileStage(const RenderTarget& target, const TileRect& rect, size_t stageOffset, bool toStage) noexcept
    {
        LinearRgba* dst { target.arena().resolvedColour };
        const size_t stride { static_cast<size_t>(target.width()) };
        const size_t rowBytes { static_cast<size_t>(rect.width) * sizeof(LinearRgba) };
        for (uint32_t row { 0U }; row < rect.height; ++row) {
            const size_t tBase { (static_cast<size_t>(rect.y + row) * stride) + static_cast<size_t>(rect.x) };
            const size_t sBase { stageOffset + (static_cast<size_t>(row) * static_cast<size_t>(rect.width)) };
            if (toStage) {
                memcpy(m_stage.data() + sBase, dst + tBase, rowBytes);
            } else {
                memcpy(dst + tBase, m_stage.data() + sBase, rowBytes);
            }
        }
    }

    /// @brief Blend tile on CPU `SIMD4`. @param target Target. @param rect Rect. @param src Source colour.
    static void blendRectCpu(RenderTarget& target, const TileRect& rect, const LinearRgba& src) noexcept
    {
        for (uint32_t row { 0U }; row < rect.height; ++row) {
            LinearRgba* rowPtr { target.arena().resolvedColour
                + (static_cast<size_t>(rect.y + row) * static_cast<size_t>(target.width()))
                + static_cast<size_t>(rect.x) };
            shadeSpanSimd4(rowPtr, src, static_cast<size_t>(rect.width));
        }
    }

    /// @brief Flush packed tile batch. @param target Target. @param batch Batch state. @param src Source colour.
    void flushBatch(RenderTarget& target, BatchState& batch, const LinearRgba& src) noexcept
    {
        if (batch.gpuHealthy) {
            for (size_t b { 0U }; b < batch.count; ++b) {
                transferTileStage(target, batch.rects[b], batch.offsets[b], true);
            }
            const opencl::ClUInt pixelCount { static_cast<opencl::ClUInt>(batch.pixels) };
            const size_t byteCount { batch.pixels * sizeof(LinearRgba) };
            const bool writeOk { m_api->enqueueWriteBuffer(m_queue, m_colourBuf, opencl::clFalse, 0U, byteCount,
                                     m_stage.data(), 0U, nullptr, nullptr)
                == opencl::clSuccess };
            const bool argsOk { writeOk
                && (m_api->setKernelArg(m_kernel, 0U, sizeof(opencl::ClMem), &m_colourBuf) == opencl::clSuccess)
                && (m_api->setKernelArg(m_kernel, 1U, sizeof(LinearRgba), &src) == opencl::clSuccess)
                && (m_api->setKernelArg(m_kernel, 2U, sizeof(opencl::ClUInt), &pixelCount) == opencl::clSuccess) };
            const bool runOk { argsOk
                && (m_api->enqueueNDRangeKernel(
                        m_queue, m_kernel, 1U, nullptr, &batch.pixels, nullptr, 0U, nullptr, nullptr)
                    == opencl::clSuccess)
                && (m_api->enqueueReadBuffer(
                        m_queue, m_colourBuf, opencl::clTrue, 0U, byteCount, m_stage.data(), 0U, nullptr, nullptr)
                    == opencl::clSuccess)
                && (m_api->finish(m_queue) == opencl::clSuccess) };
            if (runOk) {
                for (size_t b { 0U }; b < batch.count; ++b) {
                    transferTileStage(target, batch.rects[b], batch.offsets[b], false);
                }
                batch.count  = 0U;
                batch.pixels = 0U;
                return;
            }
            batch.gpuHealthy = false;
        }
        for (size_t b { 0U }; b < batch.count; ++b) {
            blendRectCpu(target, batch.rects[b], src);
        }
        batch.count  = 0U;
        batch.pixels = 0U;
    }

    /// @brief Release temporary handles inside `bufs`. @param bufs Buffer bundle to release.
    void releaseResolveBuffers(ResolvePickBuffers& bufs) const noexcept
    {
        uint32_t unused { 0U };
        if (bufs.ownsOut) {
            releaseHandle(bufs.outBuf, m_api->releaseMemObject, unused);
        }
        bufs.outBuf = nullptr;
        releaseHandle(bufs.pBuf, m_api->releaseMemObject, unused);
        releaseHandle(bufs.cBuf, m_api->releaseMemObject, unused);
        releaseHandle(bufs.dBuf, m_api->releaseMemObject, unused);
    }

    /// @brief Allocate and upload `MSAA` buffers. @param target Target. @param totalSamples Samples. @param pixels
    /// Pixels. @param bufs Out. @return Ok.
    [[nodiscard]] bool uploadResolveBuffers(
        const RenderTarget& target, size_t totalSamples, size_t pixels, ResolvePickBuffers& bufs) noexcept
    {
        opencl::ClInt err { opencl::clSuccess };
        bufs.dBuf = m_api->createBuffer(m_context, opencl::clMemReadOnly, totalSamples * sizeof(float), nullptr, &err);
        bufs.cBuf = (err == opencl::clSuccess)
            ? m_api->createBuffer(m_context, opencl::clMemReadOnly, totalSamples * sizeof(LinearRgba), nullptr, &err)
            : nullptr;
        bufs.pBuf = (err == opencl::clSuccess)
            ? m_api->createBuffer(m_context, opencl::clMemReadOnly, totalSamples * sizeof(uint32_t), nullptr, &err)
            : nullptr;
        bufs.ownsOut = (pixels > kTilePixels);
        if (bufs.ownsOut) {
            bufs.outBuf = (err == opencl::clSuccess)
                ? m_api->createBuffer(m_context, opencl::clMemReadWrite, pixels * sizeof(uint32_t), nullptr, &err)
                : nullptr;
        } else {
            bufs.outBuf = m_wordBuf;
        }
        if ((bufs.dBuf == nullptr) || (bufs.cBuf == nullptr) || (bufs.pBuf == nullptr) || (bufs.outBuf == nullptr)) {
            return false;
        }
        const float* depthSrc { (target.arena().msaaPickDepth != nullptr) ? target.arena().msaaPickDepth
                                                                          : target.arena().msaaDepth };
        return (m_api->enqueueWriteBuffer(m_queue, bufs.dBuf, opencl::clFalse, 0U, totalSamples * sizeof(float),
                    depthSrc, 0U, nullptr, nullptr)
                   == opencl::clSuccess)
            && (m_api->enqueueWriteBuffer(m_queue, bufs.cBuf, opencl::clFalse, 0U, totalSamples * sizeof(LinearRgba),
                    target.arena().msaaColour, 0U, nullptr, nullptr)
                == opencl::clSuccess)
            && (m_api->enqueueWriteBuffer(m_queue, bufs.pBuf, opencl::clFalse, 0U, totalSamples * sizeof(uint32_t),
                    target.arena().msaaPickId, 0U, nullptr, nullptr)
                == opencl::clSuccess);
    }

    /// @brief Run pick resolve kernel. @param kern Kernel. @param bufs Buffers. @param samples Samples. @param pixels
    /// Pixels. @param outPickId Output. @return True.
    [[nodiscard]] bool runResolvePickKernel(opencl::ClKernel kern, const ResolvePickBuffers& bufs, uint32_t samples,
        uint32_t pixels, uint32_t* outPickId) noexcept
    {
        const size_t globalSize { static_cast<size_t>(pixels) };
        const bool argsOk { (m_api->setKernelArg(kern, 0U, sizeof(opencl::ClMem), &bufs.dBuf) == opencl::clSuccess)
            && (m_api->setKernelArg(kern, 1U, sizeof(opencl::ClMem), &bufs.cBuf) == opencl::clSuccess)
            && (m_api->setKernelArg(kern, 2U, sizeof(opencl::ClMem), &bufs.pBuf) == opencl::clSuccess)
            && (m_api->setKernelArg(kern, 3U, sizeof(opencl::ClMem), &bufs.outBuf) == opencl::clSuccess)
            && (m_api->setKernelArg(kern, 4U, sizeof(opencl::ClUInt), &samples) == opencl::clSuccess)
            && (m_api->setKernelArg(kern, 5U, sizeof(opencl::ClUInt), &pixels) == opencl::clSuccess) };
        return argsOk
            && (m_api->enqueueNDRangeKernel(m_queue, kern, 1U, nullptr, &globalSize, nullptr, 0U, nullptr, nullptr)
                == opencl::clSuccess)
            && (m_api->enqueueReadBuffer(m_queue, bufs.outBuf, opencl::clTrue, 0U, globalSize * sizeof(uint32_t),
                    outPickId, 0U, nullptr, nullptr)
                == opencl::clSuccess)
            && (m_api->finish(m_queue) == opencl::clSuccess);
    }

    /// @brief Dispatch pick resolve. @param target Target. @param kern Kernel. @param pixels Pixels. @param samples
    /// Samples. @param totalSamples Total. @return True.
    [[nodiscard]] bool dispatchResolvePick(
        RenderTarget& target, opencl::ClKernel kern, uint32_t pixels, uint32_t samples, size_t totalSamples) noexcept
    {
        ResolvePickBuffers bufs {};
        const bool ok { uploadResolveBuffers(target, totalSamples, static_cast<size_t>(pixels), bufs)
            && runResolvePickKernel(kern, bufs, samples, pixels, target.arena().resolvedPickId) };
        releaseResolveBuffers(bufs);
        return ok;
    }

    /// @brief Dispatch sRGB encode. @param target Target. @param rect Rect. @param kern Kernel. @param outRgba8 Output.
    /// @param pixelCount Pixels. @return True.
    [[nodiscard]] bool dispatchEncodeSrgb(const RenderTarget& target, const TileRect& rect, opencl::ClKernel kern,
        uint32_t* outRgba8, size_t pixelCount) noexcept
    {
        transferTileStage(target, rect, 0U, true);
        const opencl::ClUInt count { static_cast<opencl::ClUInt>(pixelCount) };
        const bool argsOk { (m_api->enqueueWriteBuffer(m_queue, m_colourBuf, opencl::clFalse, 0U,
                                 pixelCount * sizeof(LinearRgba), m_stage.data(), 0U, nullptr, nullptr)
                                == opencl::clSuccess)
            && (m_api->setKernelArg(kern, 0U, sizeof(opencl::ClMem), &m_colourBuf) == opencl::clSuccess)
            && (m_api->setKernelArg(kern, 1U, sizeof(opencl::ClMem), &m_wordBuf) == opencl::clSuccess)
            && (m_api->setKernelArg(kern, 2U, sizeof(opencl::ClUInt), &count) == opencl::clSuccess) };
        return argsOk
            && (m_api->enqueueNDRangeKernel(m_queue, kern, 1U, nullptr, &pixelCount, nullptr, 0U, nullptr, nullptr)
                == opencl::clSuccess)
            && (m_api->enqueueReadBuffer(m_queue, m_wordBuf, opencl::clTrue, 0U, pixelCount * sizeof(uint32_t),
                    outRgba8, 0U, nullptr, nullptr)
                == opencl::clSuccess)
            && (m_api->finish(m_queue) == opencl::clSuccess);
    }

    /// @brief Encode tile to packed `RGBA8` on CPU. @param target Target. @param rect Rect. @param outRgba8 Output.
    static void encodeSrgbTileCpu(const RenderTarget& target, const TileRect& rect, uint32_t* outRgba8) noexcept
    {
        const size_t stride { static_cast<size_t>(target.width()) };
        for (uint32_t row { 0U }; row < rect.height; ++row) {
            const size_t tBase { (static_cast<size_t>(rect.y + row) * stride) + static_cast<size_t>(rect.x) };
            const size_t oBase { static_cast<size_t>(row) * static_cast<size_t>(rect.width) };
            for (uint32_t col { 0U }; col < rect.width; ++col) {
                const Rgba8 px { encodeLinearToRgba8(target.arena().resolvedColour[tBase + col]) };
                outRgba8[oBase + col] = static_cast<uint32_t>(px.r) | (static_cast<uint32_t>(px.g) << 8U)
                    | (static_cast<uint32_t>(px.b) << 16U) | (static_cast<uint32_t>(px.a) << 24U);
            }
        }
    }

    std::optional<opencl::Library> m_lib {}; ///< Loaded dynamic `OpenCL` library handle (handle 1 when not injected).
    const opencl::ApiTable* m_api { nullptr }; ///< Active `OpenCL` 1.2 dispatch table.
    opencl::ClDeviceId m_device { nullptr }; ///< Selected `OpenCL` device handle.
    opencl::ClContext m_context { nullptr }; ///< Active `OpenCL` context (handle 2).
    opencl::ClCommandQueue m_queue { nullptr }; ///< Active `OpenCL` command queue (handle 3).
    opencl::ClProgram m_program { nullptr }; ///< Compiled tile kernel program (handle 4).
    opencl::ClKernel m_kernel { nullptr }; ///< Compiled `temeraire_shade_tile2d` kernel (handle 5).
    opencl::ClMem m_colourBuf { nullptr }; ///< Batched `16 x 64x64` linear colour device buffer (handle 6).
    opencl::ClMem m_wordBuf { nullptr }; ///< `64x64` pick-ID / packed `RGBA8` output device buffer (handle 7).
    bool m_usingInjected { false }; ///< True when `m_api` came from `OpenClFaultHooks::injectedApiTable`.
    std::atomic<bool> m_inUse { false }; ///< True when claimed by an active `OpenClBackendState`.
    std::vector<LinearRgba> m_stage {}; ///< Lazily allocated batch staging buffer (zero static BSS).
};

/// @brief Implement `initialiseOpenClTileBackend`.
Status initialiseOpenClTileBackend(
    OpenClBackendState& state, const char* customLibPath, const OpenClFaultHooks& hooks) noexcept
{
    releaseOpenClTileBackend(state);
    OpenClTileRuntime* runtime { OpenClTileRuntime::acquireSlot() };
    if (runtime == nullptr) {
        state.fellBackToCpu = true;
        state.activeBackend = BackendKind::CpuSimd4;
        return Status::Ok;
    }
    if (runtime->initialise(state, customLibPath, hooks)) {
        return Status::Ok;
    }
    uint32_t released { 0U };
    runtime->releaseAll(&released);
    OpenClTileRuntime::releaseSlot(runtime);
    state.releasedHandles += released;
    state.liveHandles   = 0U;
    state.libraryLoaded = false;
    state.runtimeHandle = nullptr;
    state.fellBackToCpu = true;
    state.activeBackend = BackendKind::CpuSimd4;
    return Status::Ok;
}

/// @brief Implement `releaseOpenClTileBackend`.
void releaseOpenClTileBackend(OpenClBackendState& state) noexcept
{
    if (state.runtimeHandle != nullptr) {
        OpenClTileRuntime* runtime { static_cast<OpenClTileRuntime*>(state.runtimeHandle) };
        uint32_t released { 0U };
        runtime->releaseAll(&released);
        state.releasedHandles += released;
        OpenClTileRuntime::releaseSlot(runtime);
        state.runtimeHandle = nullptr;
    } else if (state.liveHandles > 0U) {
        state.releasedHandles += state.liveHandles;
    } else {
        // No live runtime slot or tracked handles remain to release.
    }
    state.liveHandles   = 0U;
    state.libraryLoaded = false;
    if (state.activeBackend == BackendKind::OpenClAccelerator) {
        state.activeBackend = BackendKind::CpuSimd4;
    }
}

/// @brief Implement `executeOpenClWithFallback`.
Status executeOpenClWithFallback(const OpenClBackendState& state, RenderTarget& target, const TilePartition& partition,
    const LinearRgba& src) noexcept
{
    if (!target.isBound()) {
        return Status::InvalidState;
    }
    if ((state.activeBackend == BackendKind::OpenClAccelerator) && (state.runtimeHandle != nullptr)) {
        OpenClTileRuntime* runtime { static_cast<OpenClTileRuntime*>(state.runtimeHandle) };
        return runtime->executeTiles(target, partition, src);
    }
    const bool useSimd { (state.activeBackend != BackendKind::CpuScalar) };
    return executeSolidBlendTiles(target, partition, src, useSimd);
}

/// @brief Implement `resolvePickOpenClWithFallback`.
Status resolvePickOpenClWithFallback(const OpenClBackendState& state, RenderTarget& target) noexcept
{
    if (!target.isBound()) {
        return Status::InvalidState;
    }
    if ((state.activeBackend == BackendKind::OpenClAccelerator) && (state.runtimeHandle != nullptr)) {
        OpenClTileRuntime* runtime { static_cast<OpenClTileRuntime*>(state.runtimeHandle) };
        return runtime->resolvePick(target);
    }
    target.resolve();
    return Status::Ok;
}

/// @brief Implement `encodeSrgbTileOpenClWithFallback`.
Status encodeSrgbTileOpenClWithFallback(const OpenClBackendState& state, const RenderTarget& target,
    const TileCoord& tile, uint32_t* outRgba8, size_t outCapacity) noexcept
{
    if (!target.isBound()) {
        return Status::InvalidState;
    }
    if ((state.activeBackend == BackendKind::OpenClAccelerator) && (state.runtimeHandle != nullptr)) {
        OpenClTileRuntime* runtime { static_cast<OpenClTileRuntime*>(state.runtimeHandle) };
        return runtime->encodeSrgbTile(target, tile, outRgba8, outCapacity);
    }
    return OpenClTileRuntime::encodeSrgbFallback(target, tile, outRgba8, outCapacity);
}

} // namespace temeraire
