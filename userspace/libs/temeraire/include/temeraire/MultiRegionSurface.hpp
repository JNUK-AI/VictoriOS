#pragma once

#include "temeraire/Bounds.hpp"
#include "temeraire/Colour.hpp"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace temeraire {

/// @brief Maximum shared-memory segments permitted in one surface (`Dreadnought` contract).
/// @satisfies TEM-002-01
inline constexpr size_t kMaxSurfaceSegments { 16U };

/// @brief Maximum byte capacity of one shared-memory surface segment (`4 MB`).
/// @satisfies TEM-002-01
inline constexpr uint64_t kMaxSegmentBytes { 4194304ULL };

/// @brief Maximum aggregate byte capacity across all segments (`64 MB`).
/// @satisfies TEM-002-01
inline constexpr uint64_t kMaxSurfaceBytes { 67108864ULL };

/// @brief Non-owning view over one contiguous pixel memory segment.
/// @satisfies TEM-002-01
struct SurfaceSegment final {
    /// @brief Writable byte pointer to segment backing storage.
    uint8_t* data { nullptr };
    /// @brief Segment length in bytes in `[1, 4194304]`.
    uint32_t sizeBytes { 0U };
};

/// @brief Resolved segment slot and byte offset for one addressed pixel.
/// @satisfies TEM-002-01
struct SegmentAddress final {
    /// @brief Segment array index in `[0, 15]`.
    size_t segmentIndex { 0U };
    /// @brief Byte offset within the addressed segment.
    uint32_t offsetBytes { 0U };
};

/// @brief Non-owning segmented pixel surface supporting frames up to `3840x2160`.
/// @satisfies TEM-002-01
struct MultiRegionSurface final {
    /// @brief Visible surface width in pixels.
    uint32_t width { 0U };
    /// @brief Visible surface height in pixels.
    uint32_t height { 0U };
    /// @brief Scanline pitch in bytes (`>= width * bytesPerPixel(format)`).
    uint32_t pitchBytes { 0U };
    /// @brief Pixel encoding stored in every segment.
    PixelFormat format { PixelFormat::Rgba8Srgb };
    /// @brief Active segment count in `[1, 16]`.
    size_t segmentCount { 0U };
    /// @brief Ordered array of backing memory segments.
    SurfaceSegment segments[kMaxSurfaceSegments] {};

    /// @brief Validate dimensions, segment count, and scanline pitch alignment.
    /// @return `Status::Ok` when header fields are within valid bounds.
    [[nodiscard]] Status validateHeader() const noexcept
    {
        const bool validDims { (width > 0U) && (height > 0U) && (width <= kMaxCanvasWidth)
            && (height <= kMaxCanvasHeight) };
        if ((!validDims) || (segmentCount == 0U) || (segmentCount > kMaxSurfaceSegments)) {
            return Status::OutOfBounds;
        }
        const uint32_t bpp { bytesPerPixel(format) };
        if (bpp == 0U) {
            return Status::InvalidArgument;
        }
        const uint64_t minPitch { static_cast<uint64_t>(width) * static_cast<uint64_t>(bpp) };
        if ((static_cast<uint64_t>(pitchBytes) < minPitch) || ((pitchBytes % bpp) != 0U)) {
            return Status::InvalidArgument;
        }
        return Status::Ok;
    }

    /// @brief Sum and validate individual segment pointers, alignment, and ceilings.
    /// @param outTotal Destination receiving summed backing bytes.
    /// @return `Status::Ok` when all segment descriptors are valid.
    [[nodiscard]] Status sumSegments(uint64_t& outTotal) const noexcept
    {
        if ((segmentCount == 0U) || (segmentCount > kMaxSurfaceSegments)) {
            return Status::OutOfBounds;
        }
        const uint32_t bpp { bytesPerPixel(format) };
        if (bpp == 0U) {
            return Status::InvalidArgument;
        }
        uint64_t totalBytes { 0ULL };
        for (size_t i { 0U }; i < segmentCount; ++i) {
            const SurfaceSegment& seg { segments[i] };
            if ((seg.data == nullptr) || (seg.sizeBytes == 0U) || ((seg.sizeBytes % bpp) != 0U)) {
                return Status::InvalidArgument;
            }
            if (static_cast<uint64_t>(seg.sizeBytes) > kMaxSegmentBytes) {
                return Status::OutOfBounds;
            }
            totalBytes += static_cast<uint64_t>(seg.sizeBytes);
        }
        outTotal = totalBytes;
        return Status::Ok;
    }
};

/// @brief Validate dimensions, segment bounds, alignment, and aggregate capacity.
/// @param surface Surface descriptor to validate.
/// @param outTotalBytes Optional output receiving validated total backing bytes.
/// @return `Status::Ok` when valid, otherwise `Status::InvalidArgument` or `Status::OutOfBounds`.
/// @satisfies TEM-002-01
[[nodiscard]] inline Status validateSurfaceLayout(
    const MultiRegionSurface& surface, uint64_t* outTotalBytes = nullptr) noexcept
{
    const Status headerSt { surface.validateHeader() };
    if (headerSt != Status::Ok) {
        return headerSt;
    }
    uint64_t totalBytes { 0ULL };
    const Status sumSt { surface.sumSegments(totalBytes) };
    if (sumSt != Status::Ok) {
        return sumSt;
    }
    const uint64_t requiredBytes { static_cast<uint64_t>(surface.pitchBytes) * static_cast<uint64_t>(surface.height) };
    if ((totalBytes > kMaxSurfaceBytes) || (totalBytes < requiredBytes)) {
        return Status::OutOfBounds;
    }
    if (outTotalBytes != nullptr) {
        *outTotalBytes = totalBytes;
    }
    return Status::Ok;
}

/// @brief Translate `(x, y)` coordinates into a segment index and byte offset.
/// @param surface Validated segmented surface descriptor.
/// @param x Zero-based pixel column.
/// @param y Zero-based pixel row.
/// @param outAddr Destination receiving resolved segment location.
/// @return `Status::Ok` when `(x, y)` maps inside a segment, otherwise `Status::OutOfBounds`.
/// @satisfies TEM-002-01
[[nodiscard]] inline Status resolvePixelAddress(
    const MultiRegionSurface& surface, uint32_t x, uint32_t y, SegmentAddress* outAddr) noexcept
{
    if ((outAddr == nullptr) || (x >= surface.width) || (y >= surface.height)
        || (surface.segmentCount > kMaxSurfaceSegments)) {
        return Status::OutOfBounds;
    }
    const uint32_t bpp { bytesPerPixel(surface.format) };
    if (bpp == 0U) {
        return Status::InvalidArgument;
    }
    const uint64_t pixelBytes { static_cast<uint64_t>(bpp) };
    uint64_t remaining { (static_cast<uint64_t>(y) * static_cast<uint64_t>(surface.pitchBytes))
        + (static_cast<uint64_t>(x) * pixelBytes) };
    for (size_t i { 0U }; i < surface.segmentCount; ++i) {
        const uint64_t segLen { static_cast<uint64_t>(surface.segments[i].sizeBytes) };
        if ((segLen >= pixelBytes) && (remaining <= (segLen - pixelBytes))) {
            outAddr->segmentIndex = i;
            outAddr->offsetBytes  = static_cast<uint32_t>(remaining);
            return Status::Ok;
        }
        if (remaining < segLen) {
            return Status::OutOfBounds;
        }
        remaining -= segLen;
    }
    return Status::OutOfBounds;
}

/// @brief Read one `32`-bit packed pixel word safely across segmented backing storage.
/// @param surface Source surface view.
/// @param x Zero-based column.
/// @param y Zero-based row.
/// @param outWord Destination word receiving pixel value.
/// @return `Status::Ok` when read succeeds, otherwise `Status::InvalidArgument` or `Status::OutOfBounds`.
/// @satisfies TEM-002-01
[[nodiscard]] inline Status readSurfacePixelWord(
    const MultiRegionSurface& surface, uint32_t x, uint32_t y, uint32_t* outWord) noexcept
{
    if (bytesPerPixel(surface.format) != sizeof(uint32_t)) {
        return Status::InvalidArgument;
    }
    SegmentAddress addr {};
    if ((outWord == nullptr) || (resolvePixelAddress(surface, x, y, &addr) != Status::Ok)) {
        return Status::OutOfBounds;
    }
    const SurfaceSegment& seg { surface.segments[addr.segmentIndex] };
    if (seg.data == nullptr) {
        return Status::InvalidArgument;
    }
    memcpy(outWord, seg.data + addr.offsetBytes, sizeof(uint32_t));
    return Status::Ok;
}

/// @brief Write one `32`-bit packed pixel word safely across segmented backing storage.
/// @param surface Destination surface view.
/// @param x Zero-based column.
/// @param y Zero-based row.
/// @param word Packed `32`-bit pixel word.
/// @return `Status::Ok` when write succeeds, otherwise `Status::InvalidArgument` or `Status::OutOfBounds`.
/// @satisfies TEM-002-01
[[nodiscard]] inline Status writeSurfacePixelWord(
    MultiRegionSurface& surface, uint32_t x, uint32_t y, uint32_t word) noexcept
{
    if (bytesPerPixel(surface.format) != sizeof(uint32_t)) {
        return Status::InvalidArgument;
    }
    SegmentAddress addr {};
    if (resolvePixelAddress(surface, x, y, &addr) != Status::Ok) {
        return Status::OutOfBounds;
    }
    const SurfaceSegment& seg { surface.segments[addr.segmentIndex] };
    if (seg.data == nullptr) {
        return Status::InvalidArgument;
    }
    memcpy(seg.data + addr.offsetBytes, &word, sizeof(uint32_t));
    return Status::Ok;
}

/// @brief Read one `64`-bit half-float pixel safely across `8`-byte-aligned segments.
/// @param surface Source `Rgba16Float` surface view.
/// @param x Zero-based column.
/// @param y Zero-based row.
/// @param outQword Destination receiving packed `64`-bit pixel value.
/// @return `Status::Ok` when read succeeds, otherwise `Status::InvalidArgument` or `Status::OutOfBounds`.
/// @satisfies TEM-002-05
[[nodiscard]] inline Status readSurfacePixel64(
    const MultiRegionSurface& surface, uint32_t x, uint32_t y, uint64_t* outQword) noexcept
{
    if (bytesPerPixel(surface.format) != sizeof(uint64_t)) {
        return Status::InvalidArgument;
    }
    SegmentAddress addr {};
    if ((outQword == nullptr) || (resolvePixelAddress(surface, x, y, &addr) != Status::Ok)) {
        return Status::OutOfBounds;
    }
    const SurfaceSegment& seg { surface.segments[addr.segmentIndex] };
    if (seg.data == nullptr) {
        return Status::InvalidArgument;
    }
    memcpy(outQword, seg.data + addr.offsetBytes, sizeof(uint64_t));
    return Status::Ok;
}

/// @brief Write one `64`-bit half-float pixel safely across `8`-byte-aligned segments.
/// @param surface Destination `Rgba16Float` surface view.
/// @param x Zero-based column.
/// @param y Zero-based row.
/// @param qword Packed `64`-bit `Rgba16Float` pixel value.
/// @return `Status::Ok` when write succeeds, otherwise `Status::InvalidArgument` or `Status::OutOfBounds`.
/// @satisfies TEM-002-05
[[nodiscard]] inline Status writeSurfacePixel64(
    MultiRegionSurface& surface, uint32_t x, uint32_t y, uint64_t qword) noexcept
{
    if (bytesPerPixel(surface.format) != sizeof(uint64_t)) {
        return Status::InvalidArgument;
    }
    SegmentAddress addr {};
    if (resolvePixelAddress(surface, x, y, &addr) != Status::Ok) {
        return Status::OutOfBounds;
    }
    const SurfaceSegment& seg { surface.segments[addr.segmentIndex] };
    if (seg.data == nullptr) {
        return Status::InvalidArgument;
    }
    memcpy(seg.data + addr.offsetBytes, &qword, sizeof(uint64_t));
    return Status::Ok;
}

} // namespace temeraire
