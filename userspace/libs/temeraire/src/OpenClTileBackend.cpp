#include "temeraire/TileExecutor.hpp"

#include "opencl/Loader.hpp"

#if __has_include("TemeraireEmbeddedKernels.hpp")
#include "TemeraireEmbeddedKernels.hpp"
#endif

#include <atomic>
#include <optional>
#include <stddef.h>
#include <stdint.h>
#include <string_view>

namespace temeraire {

/// @brief Bounded `OpenCL` 1.2 tile runtime owning device, context, queue, program, kernel, and buffers.
/// @satisfies TEM-009-03
class OpenClTileRuntime final {
public:
    /// @brief Maximum concurrently active `OpenCL` tile runtime slots.
    static constexpr size_t kMaxSlots { 8U };

    /// @brief Construct an empty runtime slot.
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
    /// @return True when all seven handles are live and ready for kernel dispatch.
    [[nodiscard]] bool initialise(
        OpenClBackendState& state, const char* customLibPath, const OpenClFaultHooks& hooks) noexcept
    {
        if (hooks.failLoadLibrary || (!attachApi(customLibPath, hooks))) {
            return false;
        }
        // Handle 1: library or injected ApiTable is now attached.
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

    /// @brief Release every owned `OpenCL` handle in reverse creation order.
    /// @param outReleased Optional output receiving exact count of released handles.
    void releaseAll(uint32_t* outReleased = nullptr) noexcept
    {
        uint32_t released { 0U };
        if (m_api != nullptr) {
            released += releaseBuffers();
            released += releaseProgramAndKernel();
            released += releaseContextAndQueue();
        }
        if (m_lib.has_value() || m_usingInjected) {
            ++released;
        }
        m_lib.reset();
        m_api           = nullptr;
        m_device        = nullptr;
        m_usingInjected = false;
        if (outReleased != nullptr) {
            *outReleased = released;
        }
    }

    /// @brief Dispatch `temeraire_shade_tile2d` across all dirty tiles with per-tile CPU fallback.
    /// @param target Bound render target.
    /// @param partition Disjoint dirty-tile partition.
    /// @param src Solid premultiplied linear source colour.
    /// @return `Status::Ok` on completion.
    [[nodiscard]] Status executeTiles(
        RenderTarget& target, const TilePartition& partition, const LinearRgba& src) noexcept
    {
        if (m_api == nullptr) {
            return executeSolidBlendTiles(target, partition, src, true);
        }
        bool gpuHealthy { true };
        for (size_t w { 0U }; w < partition.workerCount; ++w) {
            if (w >= kMaxWorkerQueues) {
                break;
            }
            const WorkerTileQueue& q { partition.queues[w] };
            for (size_t i { 0U }; i < q.count; ++i) {
                if (i >= kMaxTileCount) {
                    break;
                }
                if (gpuHealthy && executeSingleTileCl(target, q.tiles[i], src)) {
                    continue;
                }
                gpuHealthy = false;
                blendSingleTileCpu(target, q.tiles[i], src);
            }
        }
        return Status::Ok;
    }

private:
    /// @brief Return function-local static storage for the bounded runtime slot pool.
    /// @return Pointer to first slot in the `kMaxSlots` pool.
    [[nodiscard]] static OpenClTileRuntime* slotPool() noexcept
    {
        static OpenClTileRuntime pool[kMaxSlots] {};
        return pool;
    }

#if !__has_include("TemeraireEmbeddedKernels.hpp")
    /// @brief Standalone fallback literal matching `kernels/generic/TemeraireTiles.cl`.
    static constexpr char kFallbackCl[] = R"TEM_CL_FALLBACK(
static float temeraire_clamp_unit(float v)
{
    if (isnan(v) || isinf(v) || (v < 0.0f)) {
        return 0.0f;
    }
    if (v > 1.0f) {
        return 1.0f;
    }
    return v;
}
static uchar temeraire_linear_to_srgb8(float linear)
{
    float c   = temeraire_clamp_unit(linear);
    float enc = (c <= 0.0031308f) ? (c * 12.92f) : ((1.055f * pow(c, 1.0f / 2.4f)) - 0.055f);
    float s   = (temeraire_clamp_unit(enc) * 255.0f) + 0.5f;
    return (s >= 255.0f) ? (uchar)255 : (uchar)s;
}
__kernel void temeraire_shade_tile2d(__global float4* dst, float4 src, uint count)
{
    uint idx = get_global_id(0);
    if (idx >= count) {
        return;
    }
    float srcA = temeraire_clamp_unit(src.w);
    float invA = 1.0f - srcA;
    float4 cur = dst[idx];
    dst[idx] = (float4)(src.x + (cur.x * invA), src.y + (cur.y * invA), src.z + (cur.z * invA), srcA + (cur.w * invA));
}
__kernel void temeraire_resolve_pick(__global const float* msaaDepth, __global const float4* msaaColour,
    __global const uint* msaaPickId, __global uint* outPickId, uint samples, uint pixelCount)
{
    uint p = get_global_id(0);
    if (p >= pixelCount) {
        return;
    }
    uint base       = p * samples;
    float bestDepth = -1.0f;
    uint bestId     = 0u;
    for (uint s = 0u; s < samples; ++s) {
        uint idx  = base + s;
        uint sid  = msaaPickId[idx];
        float op  = msaaColour[idx].w;
        float dep = msaaDepth[idx];
        if ((sid != 0u) && (op > 0.0f) && (dep > bestDepth)) {
            bestDepth = dep;
            bestId    = sid;
        }
    }
    outPickId[p] = bestId;
}
__kernel void temeraire_encode_srgb(__global const float4* src, __global uint* dst, uint pixelCount)
{
    uint p = get_global_id(0);
    if (p >= pixelCount) {
        return;
    }
    float4 c = src[p];
    uint r   = (uint)temeraire_linear_to_srgb8(c.x);
    uint g   = (uint)temeraire_linear_to_srgb8(c.y);
    uint b   = (uint)temeraire_linear_to_srgb8(c.z);
    uint a   = (uint)((temeraire_clamp_unit(c.w) * 255.0f) + 0.5f);
    dst[p]   = (a << 24u) | (b << 16u) | (g << 8u) | r;
}
)TEM_CL_FALLBACK";
#endif

    /// @brief Return portable `OpenCL` 1.2 tile kernel source literal.
    /// @return Null-terminated `OpenCL` C source string.
    [[nodiscard]] static const char* kernelSource() noexcept
    {
#if __has_include("TemeraireEmbeddedKernels.hpp")
        return detail::kTemeraireTilesCl;
#else
        return kFallbackCl;
#endif
    }

    /// @brief Validate platform, device, context, and queue entry points.
    /// @param api Non-null API table pointer.
    /// @return True when discovery and queue pointers are present.
    [[nodiscard]] static bool hasDiscoveryEntries(const opencl::ApiTable* api) noexcept
    {
        const bool plat { (api->getPlatformIDs != nullptr) && (api->getDeviceIDs != nullptr) };
        const bool ctx { (api->createContext != nullptr) && (api->releaseContext != nullptr) };
        const bool queue { (api->createCommandQueue != nullptr) && (api->releaseCommandQueue != nullptr) };
        return plat && ctx && queue;
    }

    /// @brief Validate program, kernel, buffer, and command dispatch entry points.
    /// @param api Non-null API table pointer.
    /// @return True when kernel execution pointers are present.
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

    /// @brief Validate that every required `OpenCL` 1.2 function pointer is non-null.
    /// @param api Candidate API table pointer.
    /// @return True when all dispatch and lifecycle entry points are present.
    [[nodiscard]] static bool hasRequiredEntries(const opencl::ApiTable* api) noexcept
    {
        return (api != nullptr) && hasDiscoveryEntries(api) && hasKernelEntries(api);
    }

    /// @brief Attach either an injected `ApiTable` or a dynamically loaded `libOpenCL.so` library.
    /// @param customLibPath Optional explicit shared-library path.
    /// @param hooks Fault-injection hooks carrying optional `injectedApiTable`.
    /// @return True when an `OpenCL` platform and device were discovered.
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

    /// @brief Select the first available GPU or general `OpenCL` device handle.
    /// @return True when a device handle was obtained.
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

    /// @brief Create `OpenCL` context (handle 2) and command queue (handle 3).
    /// @param state Backend accounting struct updated as handles are created.
    /// @return True when both context and queue succeeded.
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

    /// @brief Compile `TemeraireTiles.cl` program (handle 4) and tile kernel (handle 5).
    /// @param state Backend accounting struct updated as handles are created.
    /// @return True when program built and kernel resolved.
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

    /// @brief Allocate `64x64` colour (handle 6) and pick-ID (handle 7) device buffers.
    /// @param state Backend accounting struct updated as handles are created.
    /// @return True when both buffers succeeded.
    [[nodiscard]] bool createBuffers(OpenClBackendState& state) noexcept
    {
        constexpr size_t kTilePixels { static_cast<size_t>(kTileSize) * static_cast<size_t>(kTileSize) };
        opencl::ClInt err { opencl::clSuccess };
        m_colourBuf
            = m_api->createBuffer(m_context, opencl::clMemReadWrite, kTilePixels * sizeof(LinearRgba), nullptr, &err);
        if ((err != opencl::clSuccess) || (m_colourBuf == nullptr)) {
            return false;
        }
        state.liveHandles = 6U;
        m_pickBuf
            = m_api->createBuffer(m_context, opencl::clMemReadWrite, kTilePixels * sizeof(uint32_t), nullptr, &err);
        if ((err != opencl::clSuccess) || (m_pickBuf == nullptr)) {
            return false;
        }
        state.liveHandles = 7U;
        return true;
    }

    /// @brief Release colour and pick-ID buffers when non-null.
    /// @return Number of released buffer handles.
    [[nodiscard]] uint32_t releaseBuffers() noexcept
    {
        uint32_t count { 0U };
        if (m_pickBuf != nullptr) {
            static_cast<void>(m_api->releaseMemObject(m_pickBuf));
            m_pickBuf = nullptr;
            ++count;
        }
        if (m_colourBuf != nullptr) {
            static_cast<void>(m_api->releaseMemObject(m_colourBuf));
            m_colourBuf = nullptr;
            ++count;
        }
        return count;
    }

    /// @brief Release kernel and program handles when non-null.
    /// @return Number of released program/kernel handles.
    [[nodiscard]] uint32_t releaseProgramAndKernel() noexcept
    {
        uint32_t count { 0U };
        if (m_kernel != nullptr) {
            static_cast<void>(m_api->releaseKernel(m_kernel));
            m_kernel = nullptr;
            ++count;
        }
        if (m_program != nullptr) {
            static_cast<void>(m_api->releaseProgram(m_program));
            m_program = nullptr;
            ++count;
        }
        return count;
    }

    /// @brief Release command queue and context handles when non-null.
    /// @return Number of released queue/context handles.
    [[nodiscard]] uint32_t releaseContextAndQueue() noexcept
    {
        uint32_t count { 0U };
        if (m_queue != nullptr) {
            static_cast<void>(m_api->releaseCommandQueue(m_queue));
            m_queue = nullptr;
            ++count;
        }
        if (m_context != nullptr) {
            static_cast<void>(m_api->releaseContext(m_context));
            m_context = nullptr;
            ++count;
        }
        return count;
    }

    /// @brief Compute clamped tile rectangle for `coord` inside `target`.
    /// @param target Bound render target.
    /// @param coord Coarse tile coordinate.
    /// @param outRect Output pixel rectangle.
    /// @return True when tile overlaps `target`.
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

    /// @brief Copy one tile between target resolved buffer and contiguous staging memory.
    /// @param target Bound render target.
    /// @param rect Clamped tile pixel bounds.
    /// @param toStage True to pack into `m_stage`, false to unpack back to `target`.
    void transferTileStage(RenderTarget& target, const TileRect& rect, bool toStage) noexcept
    {
        LinearRgba* dst { target.arena().resolvedColour };
        const size_t stride { static_cast<size_t>(target.width()) };
        for (uint32_t row { 0U }; row < rect.height; ++row) {
            const size_t tBase { (static_cast<size_t>(rect.y + row) * stride) + static_cast<size_t>(rect.x) };
            const size_t sBase { static_cast<size_t>(row) * static_cast<size_t>(rect.width) };
            for (uint32_t col { 0U }; col < rect.width; ++col) {
                if (toStage) {
                    m_stage[sBase + col] = dst[tBase + col];
                } else {
                    dst[tBase + col] = m_stage[sBase + col];
                }
            }
        }
    }

    /// @brief Blend one tile on CPU `SIMD4` when `OpenCL` is unavailable or fails mid-frame.
    /// @param target Bound render target.
    /// @param coord Coarse tile coordinate.
    /// @param src Solid premultiplied source colour.
    static void blendSingleTileCpu(RenderTarget& target, const TileCoord& coord, const LinearRgba& src) noexcept
    {
        TileRect rect {};
        if (!computeTileRect(target, coord, rect)) {
            return;
        }
        for (uint32_t row { 0U }; row < rect.height; ++row) {
            LinearRgba* rowPtr { target.arena().resolvedColour
                + (static_cast<size_t>(rect.y + row) * static_cast<size_t>(target.width()))
                + static_cast<size_t>(rect.x) };
            shadeSpanSimd4(rowPtr, src, static_cast<size_t>(rect.width));
        }
    }

    /// @brief Execute `temeraire_shade_tile2d` on the `OpenCL` queue for one dirty tile.
    /// @param target Bound render target.
    /// @param coord Coarse tile coordinate.
    /// @param src Solid premultiplied source colour.
    /// @return True when kernel executed and read back cleanly.
    [[nodiscard]] bool executeSingleTileCl(RenderTarget& target, const TileCoord& coord, const LinearRgba& src) noexcept
    {
        TileRect rect {};
        if (!computeTileRect(target, coord, rect)) {
            return true;
        }
        const opencl::ClUInt pixelCount { rect.width * rect.height };
        const size_t byteCount { static_cast<size_t>(pixelCount) * sizeof(LinearRgba) };
        const size_t globalSize { static_cast<size_t>(pixelCount) };
        transferTileStage(target, rect, true);
        if (m_api->enqueueWriteBuffer(
                m_queue, m_colourBuf, opencl::clTrue, 0U, byteCount, m_stage, 0U, nullptr, nullptr)
            != opencl::clSuccess) {
            return false;
        }
        const bool argsOk { (m_api->setKernelArg(m_kernel, 0U, sizeof(opencl::ClMem), &m_colourBuf)
                                == opencl::clSuccess)
            && (m_api->setKernelArg(m_kernel, 1U, sizeof(LinearRgba), &src) == opencl::clSuccess)
            && (m_api->setKernelArg(m_kernel, 2U, sizeof(opencl::ClUInt), &pixelCount) == opencl::clSuccess) };
        if ((!argsOk)
            || (m_api->enqueueNDRangeKernel(m_queue, m_kernel, 1U, nullptr, &globalSize, nullptr, 0U, nullptr, nullptr)
                != opencl::clSuccess)
            || (m_api->finish(m_queue) != opencl::clSuccess)
            || (m_api->enqueueReadBuffer(
                    m_queue, m_colourBuf, opencl::clTrue, 0U, byteCount, m_stage, 0U, nullptr, nullptr)
                != opencl::clSuccess)) {
            return false;
        }
        transferTileStage(target, rect, false);
        return true;
    }

    std::optional<opencl::Library> m_lib {}; ///< Loaded dynamic `OpenCL` library handle (handle 1 when not injected).
    const opencl::ApiTable* m_api { nullptr }; ///< Active `OpenCL` 1.2 dispatch table.
    opencl::ClDeviceId m_device { nullptr }; ///< Selected `OpenCL` device handle.
    opencl::ClContext m_context { nullptr }; ///< Active `OpenCL` context (handle 2).
    opencl::ClCommandQueue m_queue { nullptr }; ///< Active `OpenCL` command queue (handle 3).
    opencl::ClProgram m_program { nullptr }; ///< Compiled tile kernel program (handle 4).
    opencl::ClKernel m_kernel { nullptr }; ///< Compiled `temeraire_shade_tile2d` kernel (handle 5).
    opencl::ClMem m_colourBuf { nullptr }; ///< `64x64` linear colour staging buffer (handle 6).
    opencl::ClMem m_pickBuf { nullptr }; ///< `64x64` entity pick-ID staging buffer (handle 7).
    bool m_usingInjected { false }; ///< True when `m_api` came from `OpenClFaultHooks::injectedApiTable`.
    std::atomic<bool> m_inUse { false }; ///< True when claimed by an active `OpenClBackendState`.
    LinearRgba m_stage[static_cast<size_t>(kTileSize) * static_cast<size_t>(kTileSize)] {}; ///< Tile staging buffer.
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

} // namespace temeraire
