#pragma once

#include "temeraire/Bounds.hpp"
#include "temeraire/Colour.hpp"
#include "temeraire/DamageTracker.hpp"
#include "temeraire/MultiRegionSurface.hpp"

#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Check whether a requested `MSAA` sample count is in `{1, 2, 4, 8}`.
/// @param samples Candidate samples per pixel.
/// @return True when supported.
/// @satisfies TEM-002-02
[[nodiscard]] constexpr bool isValidSampleCount(uint32_t samples) noexcept
{
    return (samples == 1U) || (samples == 2U) || (samples == 4U) || (samples == 8U);
}

/// @brief Non-owning backing storage buffers bound to one offscreen render target.
/// @satisfies TEM-002-02
struct AttachmentArena final {
    /// @brief Linear multisample colour buffer (`pixelCount * samples`).
    LinearRgba* msaaColour { nullptr };
    /// @brief Multisample `32`-bit entity identity buffer (`pixelCount * samples`).
    uint32_t* msaaPickId { nullptr };
    /// @brief Multisample reversed-Z depth buffer (`pixelCount * samples`).
    float* msaaDepth { nullptr };
    /// @brief Resolved linear colour buffer (`pixelCount`).
    LinearRgba* resolvedColour { nullptr };
    /// @brief Resolved `32`-bit entity picking buffer (`pixelCount`).
    uint32_t* resolvedPickId { nullptr };
    /// @brief Element capacity of each multisample attachment.
    size_t sampleCapacity { 0U };
    /// @brief Element capacity of each resolved attachment.
    size_t pixelCapacity { 0U };
};

/// @brief Offscreen render target binding colour, `32`-bit identity, and reversed-Z depth attachments.
/// @satisfies TEM-002-02
class RenderTarget final {
public:
    /// @brief Construct an unbound render target.
    RenderTarget() noexcept = default;

    /// @brief Bind caller-provided attachment storage and validate dimensions and sample count.
    /// @param viewport Desired width and height in pixels.
    /// @param samples Sample count in `{1, 2, 4, 8}`.
    /// @param arena Backing attachment arena.
    /// @return `Status::Ok` when bound, or error leaving prior state unchanged.
    [[nodiscard]] Status bind(const ViewportBounds& viewport, uint32_t samples, const AttachmentArena& arena) noexcept
    {
        if (!isValidSampleCount(samples)) {
            return Status::InvalidArgument;
        }
        ViewportBounds checked {};
        if (validateViewport(static_cast<int32_t>(viewport.width), static_cast<int32_t>(viewport.height), &checked)
            != Status::Ok) {
            return Status::InvalidArgument;
        }
        const uint64_t pixels { static_cast<uint64_t>(checked.width) * static_cast<uint64_t>(checked.height) };
        const uint64_t totalSamples { pixels * static_cast<uint64_t>(samples) };
        const bool nonNull { (arena.msaaColour != nullptr) && (arena.msaaPickId != nullptr)
            && (arena.msaaDepth != nullptr) && (arena.resolvedColour != nullptr) && (arena.resolvedPickId != nullptr) };
        if (!nonNull || (static_cast<uint64_t>(arena.pixelCapacity) < pixels)
            || (static_cast<uint64_t>(arena.sampleCapacity) < totalSamples)) {
            return Status::OutOfBounds;
        }
        m_width   = checked.width;
        m_height  = checked.height;
        m_samples = samples;
        m_arena   = arena;
        m_bound   = true;
        return Status::Ok;
    }

    /// @brief Change sample count on an already-bound target without losing prior valid state on error.
    /// @param samples Requested sample count in `{1, 2, 4, 8}`.
    /// @return `Status::Ok` when updated cleanly.
    [[nodiscard]] Status setSamples(uint32_t samples) noexcept
    {
        if (!m_bound) {
            return Status::InvalidState;
        }
        if (!isValidSampleCount(samples)) {
            return Status::InvalidArgument;
        }
        const uint64_t pixels { static_cast<uint64_t>(m_width) * static_cast<uint64_t>(m_height) };
        if (static_cast<uint64_t>(m_arena.sampleCapacity) < (pixels * static_cast<uint64_t>(samples))) {
            return Status::OutOfBounds;
        }
        m_samples = samples;
        return Status::Ok;
    }

    /// @brief Clear all multisample and resolved attachments to background colour, ID zero, and far depth `0`.
    /// @param background Linear clear colour.
    void clear(const LinearRgba& background) noexcept
    {
        if (!hasValidArena()) {
            return;
        }
        const size_t pixels { static_cast<size_t>(m_width) * static_cast<size_t>(m_height) };
        const size_t totalSamples { pixels * static_cast<size_t>(m_samples) };
        for (size_t i { 0U }; i < totalSamples; ++i) {
            m_arena.msaaColour[i] = background;
            m_arena.msaaPickId[i] = 0U;
            m_arena.msaaDepth[i]  = 0.0F;
        }
        for (size_t i { 0U }; i < pixels; ++i) {
            m_arena.resolvedColour[i] = background;
            m_arena.resolvedPickId[i] = 0U;
        }
    }

    /// @brief Resolve multisample colour by linear average and picking ID by nearest covered sample.
    void resolve() noexcept
    {
        if (!hasValidArena()) {
            return;
        }
        const size_t pixels { static_cast<size_t>(m_width) * static_cast<size_t>(m_height) };
        const float invSamples { 1.0F / static_cast<float>(m_samples) };
        for (size_t p { 0U }; p < pixels; ++p) {
            const size_t base { p * static_cast<size_t>(m_samples) };
            LinearRgba sum { 0.0F, 0.0F, 0.0F, 0.0F };
            float bestDepth { -1.0F };
            uint32_t bestId { 0U };
            for (size_t s { 0U }; s < static_cast<size_t>(m_samples); ++s) {
                const LinearRgba sampleCol { m_arena.msaaColour[base + s] };
                sum.r += sampleCol.r;
                sum.g += sampleCol.g;
                sum.b += sampleCol.b;
                sum.a += sampleCol.a;
                const uint32_t sid { m_arena.msaaPickId[base + s] };
                const float sd { m_arena.msaaDepth[base + s] };
                if ((sid != 0U) && (sd > bestDepth)) {
                    bestDepth = sd;
                    bestId    = sid;
                }
            }
            m_arena.resolvedColour[p] = LinearRgba {
                sum.r * invSamples,
                sum.g * invSamples,
                sum.b * invSamples,
                sum.a * invSamples,
            };
            m_arena.resolvedPickId[p] = bestId;
        }
    }

    /// @brief Query whether valid backing storage is bound.
    /// @return True when bound and backing arena invariants hold.
    [[nodiscard]] bool isBound() const noexcept
    {
        return hasValidArena();
    }

    /// @brief Return bound width in pixels.
    /// @return Target width.
    [[nodiscard]] uint32_t width() const noexcept
    {
        return m_width;
    }

    /// @brief Return bound height in pixels.
    /// @return Target height.
    [[nodiscard]] uint32_t height() const noexcept
    {
        return m_height;
    }

    /// @brief Return active samples per pixel.
    /// @return Sample count in `{1, 2, 4, 8}`.
    [[nodiscard]] uint32_t samples() const noexcept
    {
        return m_samples;
    }

    /// @brief Access read-only attachment arena pointers and capacities.
    /// @return Const reference to bound `AttachmentArena`.
    [[nodiscard]] const AttachmentArena& arena() const noexcept
    {
        return m_arena;
    }

private:
    /// @brief Validate bound state, sample count, and viewport bounds.
    /// @return True when target dimensions and sample count are valid.
    [[nodiscard]] bool hasValidDimensions() const noexcept
    {
        return m_bound && isValidSampleCount(m_samples) && (m_width > 0U) && (m_height > 0U)
            && (m_width <= kMaxCanvasWidth) && (m_height <= kMaxCanvasHeight);
    }

    /// @brief Revalidate bound flag, dimensions, sample count, non-null pointers, and capacities.
    /// @return True when every backing buffer covers the active target dimensions.
    [[nodiscard]] bool hasValidArena() const noexcept
    {
        if (!hasValidDimensions()) {
            return false;
        }
        const uint64_t pixels { static_cast<uint64_t>(m_width) * static_cast<uint64_t>(m_height) };
        const uint64_t totalSamples { pixels * static_cast<uint64_t>(m_samples) };
        const bool nonNull { (m_arena.msaaColour != nullptr) && (m_arena.msaaPickId != nullptr)
            && (m_arena.msaaDepth != nullptr) && (m_arena.resolvedColour != nullptr)
            && (m_arena.resolvedPickId != nullptr) };
        return nonNull && (static_cast<uint64_t>(m_arena.pixelCapacity) >= pixels)
            && (static_cast<uint64_t>(m_arena.sampleCapacity) >= totalSamples);
    }

    uint32_t m_width { 0U }; ///< Bound target width in pixels.
    uint32_t m_height { 0U }; ///< Bound target height in pixels.
    uint32_t m_samples { 1U }; ///< Active samples per pixel.
    AttachmentArena m_arena {}; ///< Non-owning attachment backing pointers.
    bool m_bound { false }; ///< True after a successful `bind()`.
};

/// @brief Read one display-encoded `RGBA8` pixel from a resolved target, returning zero outside bounds.
/// @param target Source render target.
/// @param x Zero-based column coordinate from top left.
/// @param y Zero-based row coordinate from top left.
/// @return Display-encoded `RGBA8` pixel, or `(0, 0, 0, 0)` when unbound or out of bounds.
/// @satisfies TEM-002-04
[[nodiscard]] Rgba8 readResolvedPixel(const RenderTarget& target, int32_t x, int32_t y) noexcept;

/// @brief Bilinearly scale the resolved target colour attachment into `destination`.
/// @param target Source render target.
/// @param destination Validated segmented destination surface.
/// @return `Status::Ok` on success, otherwise `Status::InvalidState` or `Status::InvalidArgument`.
/// @satisfies TEM-002-04
[[nodiscard]] Status blitTargetLinearScaled(const RenderTarget& target, MultiRegionSurface& destination) noexcept;

/// @brief Copy only tiles marked dirty in `damage` from `target` into `destination`.
/// @param target Source render target matching `destination` dimensions.
/// @param damage Dirty-tile tracker.
/// @param destination Validated segmented destination surface.
/// @return `Status::Ok` on success, otherwise error status.
/// @satisfies TEM-002-04
[[nodiscard]] Status copyDirtyTilesToSurface(
    const RenderTarget& target, const DamageTracker& damage, MultiRegionSurface& destination) noexcept;

} // namespace temeraire
