#pragma once

#include "temeraire/Bounds.hpp"
#include "temeraire/Colour.hpp"
#include "temeraire/DamageTracker.hpp"
#include "temeraire/MultiRegionSurface.hpp"

#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Display-compositor colour-space tag carried in one atomic frame commit.
/// @satisfies TEM-010-01
enum class ColourSpaceTag : uint8_t {
    Srgb8 = 0U, ///< Default `sRGB` `8`-bit encoding for untagged surfaces.
    Linear8, ///< Linear-light `8`-bit encoding.
    Linear10, ///< Linear-light `10`-bit wide-range encoding.
    Hdr16Float, ///< Linear high-dynamic-range half-float encoding.
};

/// @brief Compact segment descriptor packaged for one `Dreadnought` surface commit.
/// @satisfies TEM-010-01
struct CommitSegmentDesc final {
    /// @brief Zero-based segment slot index in `[0, 15]`.
    uint8_t slotIndex { 0U };
    /// @brief Validated byte span in `[1, 4194304]`.
    uint32_t sizeBytes { 0U };
};

/// @brief One atomic frame commit packaging segments, colour space, and coalesced damage.
/// @satisfies TEM-010-01
struct FrameCommit2D final {
    /// @brief Surface pixel width in `[1, 3840]`.
    uint32_t width { 0U };
    /// @brief Surface pixel height in `[1, 2160]`.
    uint32_t height { 0U };
    /// @brief Scanline pitch in bytes.
    uint32_t pitchBytes { 0U };
    /// @brief Surface colour-space metadata tag.
    ColourSpaceTag colourSpace { ColourSpaceTag::Srgb8 };
    /// @brief Active segment descriptor count in `[1, 16]`.
    size_t segmentCount { 0U };
    /// @brief Ordered segment descriptors.
    CommitSegmentDesc segments[kMaxSurfaceSegments] {};
    /// @brief Coalesced `64x64` damage rectangles (`<= 32`).
    DamageBatch damage {};
    /// @brief Monotonic commit sequence number.
    uint64_t sequence { 0U };
};

/// @brief Map a pixel format enum onto its corresponding `Dreadnought` colour-space tag.
/// @param format Source surface pixel format.
/// @return Matching `ColourSpaceTag`.
/// @satisfies TEM-010-01
[[nodiscard]] constexpr ColourSpaceTag colourSpaceForFormat(PixelFormat format) noexcept
{
    if (format == PixelFormat::Rgb10A2Linear) {
        return ColourSpaceTag::Linear10;
    }
    if (format == PixelFormat::Rgba16Float) {
        return ColourSpaceTag::Hdr16Float;
    }
    if (format == PixelFormat::Rgba8Linear) {
        return ColourSpaceTag::Linear8;
    }
    return ColourSpaceTag::Srgb8;
}

/// @brief Return bytes per pixel for a `ColourSpaceTag`, or zero when invalid.
/// @param space Commit colour-space metadata tag.
/// @return `4U` for `8`-bit/`10`-bit tags, `8U` for `Hdr16Float`, or `0U` when invalid.
/// @satisfies TEM-010-01
[[nodiscard]] constexpr uint32_t bytesPerPixelForColourSpace(ColourSpaceTag space) noexcept
{
    switch (space) {
    case ColourSpaceTag::Srgb8:
    case ColourSpaceTag::Linear8:
    case ColourSpaceTag::Linear10:
        return 4U;
    case ColourSpaceTag::Hdr16Float:
        return 8U;
    default:
        return 0U;
    }
}

/// @brief Sum and validate segment byte lengths against per-segment and aggregate ceilings.
/// @param commit Commit packet to check.
/// @param outTotal Destination receiving summed backing byte count.
/// @return `Status::Ok` when all segment descriptors are valid.
/// @satisfies TEM-010-01
[[nodiscard]] inline Status sumCommitSegments(const FrameCommit2D& commit, uint64_t& outTotal) noexcept
{
    if ((commit.segmentCount == 0U) || (commit.segmentCount > kMaxSurfaceSegments)) {
        return Status::OutOfBounds;
    }
    const uint32_t bpp { bytesPerPixelForColourSpace(commit.colourSpace) };
    if (bpp == 0U) {
        return Status::InvalidArgument;
    }
    uint64_t totalBytes { 0ULL };
    for (size_t i { 0U }; i < commit.segmentCount; ++i) {
        const CommitSegmentDesc& d { commit.segments[i] };
        if ((d.sizeBytes == 0U) || (static_cast<uint64_t>(d.sizeBytes) > kMaxSegmentBytes)) {
            return Status::OutOfBounds;
        }
        if ((d.slotIndex >= kMaxSurfaceSegments) || ((d.sizeBytes % bpp) != 0U)) {
            return Status::InvalidArgument;
        }
        totalBytes += static_cast<uint64_t>(d.sizeBytes);
    }
    if (totalBytes > kMaxSurfaceBytes) {
        return Status::OutOfBounds;
    }
    outTotal = totalBytes;
    return Status::Ok;
}

/// @brief Validate damage rectangle count, tile alignment, non-empty area, and surface bounds.
/// @param commit Commit packet to inspect.
/// @return `Status::Ok` when every damage rectangle fits within `[0, width) x [0, height)`.
/// @satisfies TEM-010-01
[[nodiscard]] inline Status validateCommitDamage(const FrameCommit2D& commit) noexcept
{
    if (commit.damage.count > kMaxDamageRects) {
        return Status::OutOfBounds;
    }
    for (size_t i { 0U }; i < commit.damage.count; ++i) {
        const TileRect& r { commit.damage.rects[i] };
        if ((r.width == 0U) || (r.height == 0U) || ((r.x % kTileSize) != 0U) || ((r.y % kTileSize) != 0U)) {
            return Status::InvalidArgument;
        }
        const uint64_t xEnd { static_cast<uint64_t>(r.x) + static_cast<uint64_t>(r.width) };
        const uint64_t yEnd { static_cast<uint64_t>(r.y) + static_cast<uint64_t>(r.height) };
        if ((xEnd > static_cast<uint64_t>(commit.width)) || (yEnd > static_cast<uint64_t>(commit.height))) {
            return Status::OutOfBounds;
        }
    }
    return Status::Ok;
}

/// @brief Validate segment counts, pitch alignment, byte ceilings, and damage bounds on one commit.
/// @param commit Commit packet to validate.
/// @return `Status::Ok` when valid, otherwise `Status::OutOfBounds` or `Status::InvalidArgument`.
/// @satisfies TEM-010-01
[[nodiscard]] inline Status validateFrameCommit(const FrameCommit2D& commit) noexcept
{
    const bool validDims { (commit.width > 0U) && (commit.height > 0U) && (commit.width <= kMaxCanvasWidth)
        && (commit.height <= kMaxCanvasHeight) };
    if (!validDims) {
        return Status::OutOfBounds;
    }
    uint64_t totalBytes { 0ULL };
    const Status sumSt { sumCommitSegments(commit, totalBytes) };
    if (sumSt != Status::Ok) {
        return sumSt;
    }
    const uint32_t bpp { bytesPerPixelForColourSpace(commit.colourSpace) };
    const uint64_t minPitch { static_cast<uint64_t>(commit.width) * static_cast<uint64_t>(bpp) };
    if ((static_cast<uint64_t>(commit.pitchBytes) < minPitch) || ((commit.pitchBytes % bpp) != 0U)) {
        return Status::InvalidArgument;
    }
    const Status dmgSt { validateCommitDamage(commit) };
    if (dmgSt != Status::Ok) {
        return dmgSt;
    }
    const uint64_t requiredBytes { static_cast<uint64_t>(commit.pitchBytes) * static_cast<uint64_t>(commit.height) };
    return (totalBytes < requiredBytes) ? Status::InvalidArgument : Status::Ok;
}

/// @brief Build one atomic `FrameCommit2D` from a validated segmented surface and damage tracker.
/// @param surface Source multi-region surface view.
/// @param damage Dirty-tile tracker holding modified `64x64` tiles.
/// @param sequence Monotonic commit sequence identifier.
/// @param outCommit Destination commit packet.
/// @return `Status::Ok` on success, otherwise error status leaving `outCommit` unchanged.
/// @satisfies TEM-010-01
[[nodiscard]] inline Status buildAtomicFrameCommit(const MultiRegionSurface& surface, const DamageTracker& damage,
    uint64_t sequence, FrameCommit2D& outCommit) noexcept
{
    const Status layoutSt { validateSurfaceLayout(surface) };
    if (layoutSt != Status::Ok) {
        return layoutSt;
    }
    if ((damage.width() != surface.width) || (damage.height() != surface.height)) {
        return Status::InvalidArgument;
    }
    FrameCommit2D candidate {};
    candidate.width        = surface.width;
    candidate.height       = surface.height;
    candidate.pitchBytes   = surface.pitchBytes;
    candidate.colourSpace  = colourSpaceForFormat(surface.format);
    candidate.segmentCount = surface.segmentCount;
    for (size_t i { 0U }; i < surface.segmentCount; ++i) {
        candidate.segments[i].slotIndex = static_cast<uint8_t>(i);
        candidate.segments[i].sizeBytes = surface.segments[i].sizeBytes;
    }
    candidate.damage   = damage.coalesce();
    candidate.sequence = sequence;
    const Status checkSt { validateFrameCommit(candidate) };
    if (checkSt != Status::Ok) {
        return checkSt;
    }
    outCommit = candidate;
    return Status::Ok;
}

} // namespace temeraire
