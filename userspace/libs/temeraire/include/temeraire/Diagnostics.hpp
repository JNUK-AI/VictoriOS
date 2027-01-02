#pragma once

#include "temeraire/Bounds.hpp"
#include "temeraire/Colour.hpp"
#include "temeraire/RenderTarget.hpp"
#include "temeraire/TileExecutor.hpp"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

namespace temeraire {

/// @brief Accessible inspection overlay mode flags (zero-motion high-contrast option).
/// @satisfies TEM-010-03
enum class InspectionMode : uint8_t {
    Standard = 0U, ///< Normal shaded colour presentation.
    HighContrastWireframe, ///< High-contrast zero-motion wireframe and boundary mode.
};

/// @brief Per-frame plain-text telemetry summary emitted for operator diagnostics.
/// @satisfies TEM-010-03
struct FrameDiagnostics final {
    /// @brief Active backend used for the last frame.
    BackendKind backend { BackendKind::CpuSimd4 };
    /// @brief Number of dirty `64x64` tiles shaded.
    uint32_t dirtyTiles { 0U };
    /// @brief Total `64x64` tiles across the viewport.
    uint32_t totalTiles { 0U };
    /// @brief Measured frame duration in milliseconds.
    float frameMs { 0.0F };
    /// @brief Inspection mode active during rendering.
    InspectionMode mode { InspectionMode::Standard };
};

/// @brief Return short plain-text label for a `BackendKind` value.
/// @param kind Backend identifier.
/// @return Static null-terminated plain-text label.
/// @satisfies TEM-010-03
[[nodiscard]] constexpr const char* backendKindLabel(BackendKind kind) noexcept
{
    if (kind == BackendKind::OpenClAccelerator) {
        return "OPENCL";
    }
    if (kind == BackendKind::CpuSimd4) {
        return "CPU_SIMD4";
    }
    return "CPU_SCALAR";
}

/// @brief Format a single-line plain-text summary containing backend, tile damage, and frame time.
/// @param diag Frame diagnostics snapshot.
/// @param outBuf Destination character buffer.
/// @param bufBytes Capacity of `outBuf` in bytes.
/// @return Number of bytes written (excluding terminator), or `0` on invalid buffer.
/// @satisfies TEM-010-03
[[nodiscard]] inline size_t formatDiagnosticsText(const FrameDiagnostics& diag, char* outBuf, size_t bufBytes) noexcept
{
    if ((outBuf == nullptr) || (bufBytes < 32U)) {
        return 0U;
    }
    const float safeMs { (__builtin_isfinite(diag.frameMs) != 0) && (diag.frameMs >= 0.0F) ? diag.frameMs : 0.0F };
    const char* modeText { (diag.mode == InspectionMode::HighContrastWireframe) ? "HC_WIRE" : "STD" };
    const int written { snprintf(outBuf, bufBytes, "backend=%s dirtyTiles=%u/%u frameMs=%.2f mode=%s",
        backendKindLabel(diag.backend), diag.dirtyTiles, diag.totalTiles, static_cast<double>(safeMs), modeText) };
    if ((written <= 0) || (static_cast<size_t>(written) >= bufBytes)) {
        outBuf[0] = '\0';
        return 0U;
    }
    return static_cast<size_t>(written);
}

/// @brief Convert resolved identity buffer edges into high-contrast zero-motion wireframe output.
/// @param target Bound render target containing resolved colour and pick-ID buffers.
/// @return `Status::Ok` on success, or `Status::InvalidState` when target is unbound.
/// @satisfies TEM-010-03
[[nodiscard]] inline Status renderHighContrastWireframe(RenderTarget& target) noexcept
{
    if (!target.isBound()) {
        return Status::InvalidState;
    }
    const uint32_t w { target.width() };
    const uint32_t h { target.height() };
    const uint32_t* picks { target.arena().resolvedPickId };
    LinearRgba* colour { target.arena().resolvedColour };
    const LinearRgba black { 0.0F, 0.0F, 0.0F, 1.0F };
    const LinearRgba white { 1.0F, 1.0F, 1.0F, 1.0F };
    for (uint32_t y { 0U }; y < h; ++y) {
        const size_t rowBase { static_cast<size_t>(y) * static_cast<size_t>(w) };
        for (uint32_t x { 0U }; x < w; ++x) {
            const size_t idx { rowBase + static_cast<size_t>(x) };
            const uint32_t id { picks[idx] };
            const bool rightDiff { ((x + 1U) < w) && (picks[idx + 1U] != id) };
            const bool downDiff { ((y + 1U) < h) && (picks[idx + w] != id) };
            colour[idx] = (rightDiff || downDiff) ? white : black;
        }
    }
    return Status::Ok;
}

} // namespace temeraire
