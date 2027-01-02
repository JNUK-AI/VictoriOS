#include "temeraire/RenderTarget.hpp"

#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Sample a resolved linear colour pixel safely with edge clamping.
/// @param target Bound render target.
/// @param x Clamped horizontal pixel index.
/// @param y Clamped vertical pixel index.
/// @return Resolved linear colour at `(x, y)`.
/// @satisfies TEM-002-04
static LinearRgba loadClampedLinear(const RenderTarget& target, uint32_t x, uint32_t y) noexcept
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
/// @satisfies TEM-002-04
static LinearRgba sampleBilinear(const RenderTarget& target, float u, float v) noexcept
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

/// @brief Encode one linear colour and write `32`-bit or `64`-bit pixels to `destination`.
/// @param destination Validated destination surface.
/// @param x Zero-based column coordinate.
/// @param y Zero-based row coordinate.
/// @param colour Source linear pixel.
/// @return `Status::Ok` on success, otherwise error status.
/// @satisfies TEM-002-04
static Status writeEncodedPixel(
    MultiRegionSurface& destination, uint32_t x, uint32_t y, const LinearRgba& colour) noexcept
{
    if (destination.format == PixelFormat::Rgba16Float) {
        return writeSurfacePixel64(destination, x, y, encodeLinearToRgba16Float(colour));
    }
    const uint32_t word { encodeLinearToFormat(colour, destination.format) };
    return writeSurfacePixelWord(destination, x, y, word);
}

/// @brief Copy one coarse tile rectangle from `target` into `destination`.
/// @param target Bound render target matching destination size.
/// @param tx Tile column index.
/// @param ty Tile row index.
/// @param destination Validated destination surface.
/// @return `Status::Ok` on success, otherwise error status.
/// @satisfies TEM-002-04
static Status copySingleTile(
    const RenderTarget& target, uint32_t tx, uint32_t ty, MultiRegionSurface& destination) noexcept
{
    const uint32_t x0 { tx * kTileSize };
    const uint32_t y0 { ty * kTileSize };
    const uint32_t x1 { ((x0 + kTileSize) > target.width()) ? target.width() : (x0 + kTileSize) };
    const uint32_t y1 { ((y0 + kTileSize) > target.height()) ? target.height() : (y0 + kTileSize) };
    for (uint32_t y { y0 }; y < y1; ++y) {
        const size_t rowBase { static_cast<size_t>(y) * static_cast<size_t>(target.width()) };
        for (uint32_t x { x0 }; x < x1; ++x) {
            const Status st { writeEncodedPixel(destination, x, y, target.arena().resolvedColour[rowBase + x]) };
            if (st != Status::Ok) {
                return st;
            }
        }
    }
    return Status::Ok;
}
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
    const float invW { (destination.width > 1U) ? (1.0F / static_cast<float>(destination.width - 1U)) : 0.0F };
    const float invH { (destination.height > 1U) ? (1.0F / static_cast<float>(destination.height - 1U)) : 0.0F };
    for (uint32_t y { 0U }; y < destination.height; ++y) {
        const float v { static_cast<float>(y) * invH };
        for (uint32_t x { 0U }; x < destination.width; ++x) {
            const float u { static_cast<float>(x) * invW };
            const Status st { writeEncodedPixel(destination, x, y, sampleBilinear(target, u, v)) };
            if (st != Status::Ok) {
                return st;
            }
        }
    }
    return Status::Ok;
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
            const Status st { copySingleTile(target, tx, ty, destination) };
            if (st != Status::Ok) {
                return st;
            }
        }
    }
    return Status::Ok;
}

} // namespace temeraire
