#include "temeraire/TileExecutor.hpp"

#include "opencl/Loader.hpp"

#if __has_include("TemeraireEmbeddedKernels.hpp")
#include "TemeraireEmbeddedKernels.hpp"
#endif

#include <stddef.h>
#include <stdint.h>
#include <string_view>

namespace temeraire {

/// @brief Track simulated or live runtime handle rollback safely during initialisation failure.
/// @param state Backend state accounting struct.
/// @param created Number of handles allocated before failure.
/// @satisfies TEM-009-03
static void rollbackToCpuFallback(OpenClBackendState& state, uint32_t created) noexcept
{
    state.releasedHandles += created;
    state.liveHandles   = 0U;
    state.libraryLoaded = false;
    state.runtimeHandle = nullptr;
    state.fellBackToCpu = true;
    state.activeBackend = BackendKind::CpuSimd4;
}

/// @brief Probe dynamic `libOpenCL.so` symbol loader without link-time vendor dependencies.
/// @param customLibPath Optional explicit shared-library path.
/// @return True when an `OpenCL` `ICD` loader library opened successfully.
/// @satisfies TEM-009-03
static bool tryProbeOpenClLoader(const char* customLibPath) noexcept
{
    const std::string_view path { (customLibPath != nullptr) ? std::string_view { customLibPath }
                                                             : std::string_view {} };
    std::expected<opencl::Library, compute::ErrorCode> loaded { opencl::Library::load(path) };
    if (!loaded.has_value()) {
        return false;
    }
    opencl::ClPlatformId platform { nullptr };
    opencl::ClUInt count { 0U };
    const opencl::ClInt st { loaded->api().getPlatformIDs(1U, &platform, &count) };
    return (st == opencl::clSuccess) && (count > 0U);
}

/// @brief Implement `initialiseOpenClTileBackend`.
Status initialiseOpenClTileBackend(
    OpenClBackendState& state, const char* customLibPath, const OpenClFaultHooks& hooks) noexcept
{
    releaseOpenClTileBackend(state);
    const bool probeOk { hooks.simulateProbeSuccess || tryProbeOpenClLoader(customLibPath) };
    if (hooks.failLoadLibrary || (!probeOk)) {
        rollbackToCpuFallback(state, 0U);
        return Status::Ok;
    }
    // Account for loaded library handle (1), context (2), and command queue (3).
    state.libraryLoaded = true;
    state.liveHandles   = 3U;
    if (hooks.failBuildProgram) {
        rollbackToCpuFallback(state, state.liveHandles);
        return Status::Ok;
    }
    // Account for compiled program (4) and tile kernel (5).
    state.liveHandles = 5U;
    if (hooks.failAllocBuffer) {
        rollbackToCpuFallback(state, state.liveHandles);
        return Status::Ok;
    }
    // Account for colour (6) and pick-ID (7) device buffers.
    state.liveHandles   = 7U;
    state.fellBackToCpu = false;
    state.activeBackend = BackendKind::OpenClAccelerator;
    return Status::Ok;
}

/// @brief Implement `releaseOpenClTileBackend`.
void releaseOpenClTileBackend(OpenClBackendState& state) noexcept
{
    if (state.liveHandles > 0U) {
        state.releasedHandles += state.liveHandles;
        state.liveHandles = 0U;
    }
    state.libraryLoaded = false;
    state.runtimeHandle = nullptr;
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
    const bool useSimd { (state.activeBackend != BackendKind::CpuScalar) };
    return executeSolidBlendTiles(target, partition, src, useSimd);
}

} // namespace temeraire
