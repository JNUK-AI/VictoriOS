#include "temeraire/Colour.hpp"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Evaluate the exact scalar `sRGB` opto-electronic transfer function.
/// @param linear Clamped linear-light value in `[0, 1]`.
/// @return Encoded `8`-bit `sRGB` code value.
/// @satisfies TEM-001-04
static uint8_t evalExactSrgb8(float linear) noexcept
{
    float enc { 0.0F };
    if (linear <= 0.0031308F) {
        enc = linear * 12.92F;
    } else {
        enc = (1.055F * __builtin_powf(linear, 1.0F / 2.4F)) - 0.055F;
    }
    const float clamped { clampLinearUnit(enc) };
    const float scaled { (clamped * 255.0F) + 0.5F };
    if (scaled >= 255.0F) {
        return 255U;
    }
    return static_cast<uint8_t>(scaled);
}

/// @brief Lookup and return the monotonic `sRGB` byte for one quantised index in `[0, 4095]`.
/// @param idx Quantised lookup index.
/// @return Monotonic `8`-bit `sRGB` code value.
/// @satisfies TEM-001-04
static uint8_t lookupSrgbEntry(size_t idx) noexcept
{
    static constexpr size_t kLutSize { 4096U };
    struct Table final {
        /// @brief Precomputed `sRGB` bytes.
        uint8_t data[kLutSize] {};
    };
    static const Table kTable = []() noexcept -> Table {
        Table table {};
        uint8_t prev { 0U };
        const float denom { static_cast<float>(kLutSize - 1U) };
        for (size_t i { 0U }; i < kLutSize; ++i) {
            uint8_t val { evalExactSrgb8(static_cast<float>(i) / denom) };
            if (val < prev) {
                val = prev;
            }
            table.data[i] = val;
            prev          = val;
        }
        return table;
    }();
    const size_t safeIdx { (idx >= kLutSize) ? (kLutSize - 1U) : idx };
    return kTable.data[safeIdx];
}
/// @brief Implement `encodeLinearChannelToSrgb8`.

uint8_t encodeLinearChannelToSrgb8(float linear) noexcept
{
    const float c { clampLinearUnit(linear) };
    const size_t idx { static_cast<size_t>((c * 4095.0F) + 0.5F) };
    return lookupSrgbEntry(idx);
}
/// @brief Implement `encodeLinearToRgbx32`.

uint32_t encodeLinearToRgbx32(const LinearRgba& colour) noexcept
{
    const uint32_t r { static_cast<uint32_t>(encodeLinearChannelToSrgb8(colour.r)) };
    const uint32_t g { static_cast<uint32_t>(encodeLinearChannelToSrgb8(colour.g)) };
    const uint32_t b { static_cast<uint32_t>(encodeLinearChannelToSrgb8(colour.b)) };
    return 0xFF000000U | (b << 16U) | (g << 8U) | r;
}
/// @brief Implement `encodeLinearToBgrx32`.

uint32_t encodeLinearToBgrx32(const LinearRgba& colour) noexcept
{
    const uint32_t r { static_cast<uint32_t>(encodeLinearChannelToSrgb8(colour.r)) };
    const uint32_t g { static_cast<uint32_t>(encodeLinearChannelToSrgb8(colour.g)) };
    const uint32_t b { static_cast<uint32_t>(encodeLinearChannelToSrgb8(colour.b)) };
    return 0xFF000000U | (r << 16U) | (g << 8U) | b;
}
/// @brief Implement `encodeLinearToRgb10A2`.

uint32_t encodeLinearToRgb10A2(const LinearRgba& colour) noexcept
{
    const float rF { clampLinearUnit(colour.r) * 1023.0F };
    const float gF { clampLinearUnit(colour.g) * 1023.0F };
    const float bF { clampLinearUnit(colour.b) * 1023.0F };
    const float aF { clampLinearUnit(colour.a) * 3.0F };
    const uint32_t r { static_cast<uint32_t>(rF + 0.5F) };
    const uint32_t g { static_cast<uint32_t>(gF + 0.5F) };
    const uint32_t b { static_cast<uint32_t>(bF + 0.5F) };
    const uint32_t a { static_cast<uint32_t>(aF + 0.5F) };
    return (a << 30U) | (b << 20U) | (g << 10U) | r;
}
/// @brief Implement `encodeLinearToRgba8`.

Rgba8 encodeLinearToRgba8(const LinearRgba& colour) noexcept
{
    const float aF { clampLinearUnit(colour.a) * 255.0F };
    return Rgba8 {
        encodeLinearChannelToSrgb8(colour.r),
        encodeLinearChannelToSrgb8(colour.g),
        encodeLinearChannelToSrgb8(colour.b),
        static_cast<uint8_t>(aF + 0.5F),
    };
}
/// @brief Implement `encodeLinearToRgba16Float`.

uint64_t encodeLinearToRgba16Float(const LinearRgba& colour) noexcept
{
    const uint64_t r { static_cast<uint64_t>(floatToHalf(colour.r)) };
    const uint64_t g { static_cast<uint64_t>(floatToHalf(colour.g)) };
    const uint64_t b { static_cast<uint64_t>(floatToHalf(colour.b)) };
    const uint64_t a { static_cast<uint64_t>(floatToHalf(clampLinearUnit(colour.a))) };
    return r | (g << 16U) | (b << 32U) | (a << 48U);
}
/// @brief Implement `encodeLinearToFormat`.

uint32_t encodeLinearToFormat(const LinearRgba& colour, PixelFormat format) noexcept
{
    if (format == PixelFormat::Rgba16Float) {
        return static_cast<uint32_t>(encodeLinearToRgba16Float(colour) & 0xFFFFFFFFULL);
    }
    if (format == PixelFormat::Rgb10A2Linear) {
        return encodeLinearToRgb10A2(colour);
    }
    if (format == PixelFormat::Bgrx32Srgb) {
        return encodeLinearToBgrx32(colour);
    }
    if (format == PixelFormat::Rgbx32Srgb) {
        return encodeLinearToRgbx32(colour);
    }
    if (format == PixelFormat::Rgba8Linear) {
        const uint32_t r { static_cast<uint32_t>((clampLinearUnit(colour.r) * 255.0F) + 0.5F) };
        const uint32_t g { static_cast<uint32_t>((clampLinearUnit(colour.g) * 255.0F) + 0.5F) };
        const uint32_t b { static_cast<uint32_t>((clampLinearUnit(colour.b) * 255.0F) + 0.5F) };
        const uint32_t a { static_cast<uint32_t>((clampLinearUnit(colour.a) * 255.0F) + 0.5F) };
        return (a << 24U) | (b << 16U) | (g << 8U) | r;
    }
    const Rgba8 p { encodeLinearToRgba8(colour) };
    return (static_cast<uint32_t>(p.a) << 24U) | (static_cast<uint32_t>(p.b) << 16U)
        | (static_cast<uint32_t>(p.g) << 8U) | static_cast<uint32_t>(p.r);
}

} // namespace temeraire
