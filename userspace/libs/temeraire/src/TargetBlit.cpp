#include "temeraire/RenderTarget.hpp"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace temeraire {

/// @brief Contiguous span-optimised target presentation and bilinear scaling helper.
/// @satisfies TEM-002-04
class TargetBlitter final {
public:
    /// @brief Copy and encode a linear colour row span `[x0, x1)` into `destination`.
    /// @param target Bound render target.
    /// @param destination Validated destination surface.
    /// @param py Row coordinate.
    /// @param x0 Inclusive start column.
    /// @param x1 Exclusive end column.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] static Status copyRowSpan(
        const RenderTarget& target, MultiRegionSurface& destination, uint32_t py, uint32_t x0, uint32_t x1) noexcept
    {
        const uint32_t bpp { bytesPerPixel(destination.format) };
        if (bpp == 0U) {
            return Status::InvalidArgument;
        }
        const size_t rowBase { static_cast<size_t>(py) * static_cast<size_t>(target.width()) };
        const LinearRgba* srcRow { target.arena().resolvedColour + rowBase };
        uint32_t x { x0 };
        while (x < x1) {
            SegmentAddress addr {};
            if (resolvePixelAddress(destination, x, py, &addr) != Status::Ok) {
                return Status::OutOfBounds;
            }
            const SurfaceSegment& seg { destination.segments[addr.segmentIndex] };
            if ((seg.data == nullptr) || (addr.offsetBytes >= seg.sizeBytes)) {
                return Status::InvalidArgument;
            }
            const uint32_t availPx { (seg.sizeBytes - addr.offsetBytes) / bpp };
            const uint32_t remPx { x1 - x };
            const uint32_t spanPx { (availPx < remPx) ? availPx : remPx };
            if (spanPx == 0U) {
                return Status::OutOfBounds;
            }
            encodeContiguousSpan(srcRow + x, seg.data + addr.offsetBytes, spanPx, destination.format);
            x += spanPx;
        }
        return Status::Ok;
    }

    /// @brief Copy one dirty `64x64` tile from `target` into `destination`.
    /// @param target Bound render target.
    /// @param tx Tile column index.
    /// @param ty Tile row index.
    /// @param destination Validated destination surface.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] static Status copyDirtyTile(
        const RenderTarget& target, uint32_t tx, uint32_t ty, MultiRegionSurface& destination) noexcept
    {
        const uint32_t x0 { tx * kTileSize };
        const uint32_t y0 { ty * kTileSize };
        const uint32_t x1 { ((x0 + kTileSize) > target.width()) ? target.width() : (x0 + kTileSize) };
        const uint32_t y1 { ((y0 + kTileSize) > target.height()) ? target.height() : (y0 + kTileSize) };
        for (uint32_t y { y0 }; y < y1; ++y) {
            const Status st { copyRowSpan(target, destination, y, x0, x1) };
            if (st != Status::Ok) {
                return st;
            }
        }
        return Status::Ok;
    }

    /// @brief Scale `target` bilinearly into `destination` using contiguous segment writes.
    /// @param target Bound render target.
    /// @param destination Validated destination surface.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] static Status blitScaled(const RenderTarget& target, MultiRegionSurface& destination) noexcept
    {
        const uint32_t bpp { bytesPerPixel(destination.format) };
        if (bpp == 0U) {
            return Status::InvalidArgument;
        }
        const float invW { (destination.width > 1U) ? (1.0F / static_cast<float>(destination.width - 1U)) : 0.0F };
        const float invH { (destination.height > 1U) ? (1.0F / static_cast<float>(destination.height - 1U)) : 0.0F };
        for (uint32_t y { 0U }; y < destination.height; ++y) {
            const float v { static_cast<float>(y) * invH };
            const Status st { blitScaledRow(target, destination, y, v, invW) };
            if (st != Status::Ok) {
                return st;
            }
        }
        return Status::Ok;
    }

private:
    /// @brief Sample a resolved linear colour pixel safely with edge clamping.
    /// @param target Bound render target.
    /// @param x Clamped horizontal pixel index.
    /// @param y Clamped vertical pixel index.
    /// @return Resolved linear colour at `(x, y)`.
    [[nodiscard]] static LinearRgba loadClampedLinear(const RenderTarget& target, uint32_t x, uint32_t y) noexcept
    {
        const uint32_t cx { (x >= target.width()) ? (target.width() - 1U) : x };
        const uint32_t cy { (y >= target.height()) ? (target.height() - 1U) : y };
        const size_t idx { (static_cast<size_t>(cy) * static_cast<size_t>(target.width())) + static_cast<size_t>(cx) };
        return target.arena().resolvedColour[idx];
    }

    /// @brief Bilinearly interpolate a resolved linear colour at normalised `UV` coordinates.
    /// @param target Bound render target.
    /// @param u Horizontal sample position in `[0, 1]`.
    /// @param v Vertical sample position in `[0, 1]`.
    /// @return Interpolated linear `RGBA` sample.
    [[nodiscard]] static LinearRgba sampleBilinear(const RenderTarget& target, float u, float v) noexcept
    {
        const float fx { clampLinearUnit(u) * static_cast<float>(target.width() - 1U) };
        const float fy { clampLinearUnit(v) * static_cast<float>(target.height() - 1U) };
        const uint32_t x0 { static_cast<uint32_t>(fx) };
        const uint32_t y0 { static_cast<uint32_t>(fy) };
        const float tx { fx - static_cast<float>(x0) };
        const float ty { fy - static_cast<float>(y0) };
        const LinearRgba p00 { loadClampedLinear(target, x0, y0) };
        const LinearRgba p10 { loadClampedLinear(target, x0 + 1U, y0) };
        const LinearRgba p01 { loadClampedLinear(target, x0, y0 + 1U) };
        const LinearRgba p11 { loadClampedLinear(target, x0 + 1U, y0 + 1U) };
        const float w00 { (1.0F - tx) * (1.0F - ty) };
        const float w10 { tx * (1.0F - ty) };
        const float w01 { (1.0F - tx) * ty };
        const float w11 { tx * ty };
        return LinearRgba {
            (p00.r * w00) + (p10.r * w10) + (p01.r * w01) + (p11.r * w11),
            (p00.g * w00) + (p10.g * w10) + (p01.g * w01) + (p11.g * w11),
            (p00.b * w00) + (p10.b * w10) + (p01.b * w01) + (p11.b * w11),
            (p00.a * w00) + (p10.a * w10) + (p01.a * w01) + (p11.a * w11),
        };
    }

    /// @brief Encode one linear colour directly into a contiguous `uint8_t` destination slot.
    /// @param colour Source linear pixel.
    /// @param dst Destination byte address.
    /// @param format Destination pixel encoding.
    static void encodeIntoSlot(const LinearRgba& colour, uint8_t* dst, PixelFormat format) noexcept
    {
        if (format == PixelFormat::Rgba16Float) {
            const uint64_t qword { encodeLinearToRgba16Float(colour) };
            memcpy(dst, &qword, sizeof(uint64_t));
            return;
        }
        const uint32_t word { encodeLinearToFormat(colour, format) };
        memcpy(dst, &word, sizeof(uint32_t));
    }

    /// @brief Encode `count` consecutive linear pixels into one segment memory span.
    /// @param src Linear pixel array.
    /// @param dst Segment byte pointer.
    /// @param count Number of pixels to write.
    /// @param format Destination pixel encoding.
    static void encodeContiguousSpan(const LinearRgba* src, uint8_t* dst, uint32_t count, PixelFormat format) noexcept
    {
        const uint32_t bpp { bytesPerPixel(format) };
        for (uint32_t i { 0U }; i < count; ++i) {
            encodeIntoSlot(src[i], dst + (static_cast<size_t>(i) * static_cast<size_t>(bpp)), format);
        }
    }

    /// @brief Bilinearly scale one row into `destination` across segment spans.
    /// @param target Bound render target.
    /// @param destination Validated destination surface.
    /// @param y Destination row coordinate.
    /// @param v Normalised vertical sample position.
    /// @param invW Reciprocal of `max(1, destination.width - 1)`.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] static Status blitScaledRow(
        const RenderTarget& target, MultiRegionSurface& destination, uint32_t y, float v, float invW) noexcept
    {
        const uint32_t bpp { bytesPerPixel(destination.format) };
        uint32_t x { 0U };
        while (x < destination.width) {
            SegmentAddress addr {};
            if (resolvePixelAddress(destination, x, y, &addr) != Status::Ok) {
                return Status::OutOfBounds;
            }
            const SurfaceSegment& seg { destination.segments[addr.segmentIndex] };
            if ((seg.data == nullptr) || (addr.offsetBytes >= seg.sizeBytes)) {
                return Status::InvalidArgument;
            }
            const uint32_t availPx { (seg.sizeBytes - addr.offsetBytes) / bpp };
            const uint32_t remPx { destination.width - x };
            const uint32_t spanPx { (availPx < remPx) ? availPx : remPx };
            if (spanPx == 0U) {
                return Status::OutOfBounds;
            }
            uint8_t* dst { seg.data + addr.offsetBytes };
            for (uint32_t i { 0U }; i < spanPx; ++i) {
                const float u { static_cast<float>(x + i) * invW };
                encodeIntoSlot(sampleBilinear(target, u, v), dst + (static_cast<size_t>(i) * bpp), destination.format);
            }
            x += spanPx;
        }
        return Status::Ok;
    }
};

/// @brief Implement `readResolvedPixel`.
Rgba8 readResolvedPixel(const RenderTarget& target, int32_t x, int32_t y) noexcept
{
    if ((!target.isBound()) || (x < 0) || (y < 0)) {
        return Rgba8 { 0U, 0U, 0U, 0U };
    }
    const uint32_t ux { static_cast<uint32_t>(x) };
    const uint32_t uy { static_cast<uint32_t>(y) };
    if ((ux >= target.width()) || (uy >= target.height())) {
        return Rgba8 { 0U, 0U, 0U, 0U };
    }
    const size_t idx { (static_cast<size_t>(uy) * static_cast<size_t>(target.width())) + static_cast<size_t>(ux) };
    return encodeLinearToRgba8(target.arena().resolvedColour[idx]);
}

/// @brief Implement `blitTargetLinearScaled`.
Status blitTargetLinearScaled(const RenderTarget& target, MultiRegionSurface& destination) noexcept
{
    if (!target.isBound()) {
        return Status::InvalidState;
    }
    const Status layoutSt { validateSurfaceLayout(destination) };
    if (layoutSt != Status::Ok) {
        return layoutSt;
    }
    if ((target.width() == destination.width) && (target.height() == destination.height)) {
        for (uint32_t y { 0U }; y < destination.height; ++y) {
            const Status st { TargetBlitter::copyRowSpan(target, destination, y, 0U, destination.width) };
            if (st != Status::Ok) {
                return st;
            }
        }
        return Status::Ok;
    }
    return TargetBlitter::blitScaled(target, destination);
}

/// @brief Implement `copyDirtyTilesToSurface`.
Status copyDirtyTilesToSurface(
    const RenderTarget& target, const DamageTracker& damage, MultiRegionSurface& destination) noexcept
{
    if (!target.isBound()) {
        return Status::InvalidState;
    }
    if ((target.width() != destination.width) || (target.height() != destination.height)
        || (damage.width() != destination.width) || (damage.height() != destination.height)) {
        return Status::InvalidArgument;
    }
    const Status layoutSt { validateSurfaceLayout(destination) };
    if (layoutSt != Status::Ok) {
        return layoutSt;
    }
    for (uint32_t ty { 0U }; ty < damage.tileRows(); ++ty) {
        for (uint32_t tx { 0U }; tx < damage.tileCols(); ++tx) {
            if (!damage.isTileDirty(tx, ty)) {
                continue;
            }
            const Status st { TargetBlitter::copyDirtyTile(target, tx, ty, destination) };
            if (st != Status::Ok) {
                return st;
            }
        }
    }
    return Status::Ok;
}

} // namespace temeraire
