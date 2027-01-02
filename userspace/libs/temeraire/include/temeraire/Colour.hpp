#pragma once

#include <math.h>
#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Supported surface pixel channel encodings.
/// @satisfies TEM-001-03
enum class PixelFormat : uint8_t {
    Rgba8Srgb = 0U, ///< Display-encoded `sRGB` `RGBA8` (`R` in LSB).
    Rgbx32Srgb, ///< Display-encoded `sRGB` `RGBX32` matching `/dev/fb0` mode `1`.
    Bgrx32Srgb, ///< Display-encoded `sRGB` `BGRX32` matching `/dev/fb0` mode `2`.
    Rgba8Linear, ///< Linear-light `8`-bit `RGBA8` channels.
    Rgb10A2Linear, ///< Linear-light `10`-bit RGB with `2`-bit alpha (`R` in bits `0..9`).
    Rgba16Float, ///< Linear-light IEEE-754 binary16 `RGBA` texels.
};

/// @brief Linear-light floating-point `RGBA` pixel value.
/// @satisfies TEM-001-03
struct LinearRgba final {
    /// @brief Red linear radiance or premultiplied channel.
    float r { 0.0F };
    /// @brief Green linear radiance or premultiplied channel.
    float g { 0.0F };
    /// @brief Blue linear radiance or premultiplied channel.
    float b { 0.0F };
    /// @brief Linear opacity in `[0, 1]`.
    float a { 1.0F };
};

/// @brief Display-encoded `8`-bit `RGBA` pixel tuple.
/// @satisfies TEM-001-03
struct Rgba8 final {
    /// @brief Red byte.
    uint8_t r { 0U };
    /// @brief Green byte.
    uint8_t g { 0U };
    /// @brief Blue byte.
    uint8_t b { 0U };
    /// @brief Alpha byte.
    uint8_t a { 255U };
};

/// @brief Clamp a linear float value into `[0, 1]`, mapping non-finite values to zero.
/// @param value Input scalar value.
/// @return Finite clamped scalar in `[0, 1]`.
/// @satisfies TEM-001-04
[[nodiscard]] inline float clampLinearUnit(float value) noexcept
{
    if (!(__builtin_isfinite(value) != 0)) {
        return 0.0F;
    }
    if (value < 0.0F) {
        return 0.0F;
    }
    if (value > 1.0F) {
        return 1.0F;
    }
    return value;
}

/// @brief Return bytes per pixel for a supported `PixelFormat`, or zero when invalid.
/// @param format Surface pixel format enum value.
/// @return `4U` for packed `32`-bit formats, `8U` for `Rgba16Float`, or `0U` when invalid.
/// @satisfies TEM-001-03
[[nodiscard]] constexpr uint32_t bytesPerPixel(PixelFormat format) noexcept
{
    switch (format) {
    case PixelFormat::Rgba8Srgb:
    case PixelFormat::Rgbx32Srgb:
    case PixelFormat::Bgrx32Srgb:
    case PixelFormat::Rgba8Linear:
    case PixelFormat::Rgb10A2Linear:
        return 4U;
    case PixelFormat::Rgba16Float:
        return 8U;
    default:
        return 0U;
    }
}

/// @brief Convert one IEEE-754 single-precision float into a finite binary16 bit pattern.
/// @param value Input single-precision floating-point value.
/// @return Encoded `16`-bit half-float (`0x0000U` for `NaN`, clamped finite max for overflow or infinity).
/// @satisfies TEM-001-03
[[nodiscard]] inline uint16_t floatToHalf(float value) noexcept
{
    const uint32_t bits { __builtin_bit_cast(uint32_t, value) };
    const uint32_t sign { (bits >> 16U) & 0x8000U };
    const uint32_t exp { (bits >> 23U) & 0xFFU };
    const uint32_t mant { bits & 0x7FFFFFU };
    if ((exp == 0xFFU) && (mant != 0U)) {
        return 0x0000U;
    }
    if (exp >= 143U) {
        return static_cast<uint16_t>(sign | 0x7BFFU);
    }
    if (exp >= 113U) {
        const uint32_t halfExp { (exp - 112U) << 10U };
        const uint32_t halfMant { mant >> 13U };
        const uint32_t rem { mant & 0x1FFFU };
        const uint32_t roundBit { ((rem > 0x1000U) || ((rem == 0x1000U) && ((halfMant & 1U) != 0U))) ? 1U : 0U };
        const uint32_t packed { halfExp + halfMant + roundBit };
        return static_cast<uint16_t>(sign | ((packed >= 0x7C00U) ? 0x7BFFU : packed));
    }
    if (exp < 103U) {
        return static_cast<uint16_t>(sign);
    }
    const uint32_t shift { 126U - exp };
    const uint32_t subMant { (mant | 0x800000U) >> shift };
    return static_cast<uint16_t>(sign | subMant);
}

/// @brief Convert one IEEE-754 binary16 value into a finite single-precision float.
/// @param bits Raw `16`-bit half-float bit pattern.
/// @return Decoded float (returns `0.0F` for `NaN` or infinity).
/// @satisfies TEM-001-03
[[nodiscard]] inline float halfToFloat(uint16_t bits) noexcept
{
    const uint32_t sign { (static_cast<uint32_t>(bits) >> 15U) & 1U };
    const uint32_t exp { (static_cast<uint32_t>(bits) >> 10U) & 0x1FU };
    const uint32_t frac { static_cast<uint32_t>(bits) & 0x3FFU };
    if (exp == 0x1FU) {
        return 0.0F;
    }
    float magnitude { 0.0F };
    if (exp == 0U) {
        magnitude = static_cast<float>(frac) * (1.0F / 16777216.0F);
    } else {
        const int32_t shift { static_cast<int32_t>(exp) - 15 };
        const float powScale { __builtin_ldexpf(1.0F, shift) };
        magnitude = (1.0F + (static_cast<float>(frac) * (1.0F / 1024.0F))) * powScale;
    }
    return (sign != 0U) ? -magnitude : magnitude;
}

/// @brief Convert one `sRGB` channel in `[0, 1]` to linear light.
/// @param srgb Encoded channel value.
/// @return Linear-light channel value in `[0, 1]`.
/// @satisfies TEM-001-03
[[nodiscard]] inline float srgbChannelToLinear(float srgb) noexcept
{
    const float c { clampLinearUnit(srgb) };
    if (c <= 0.04045F) {
        return c * (1.0F / 12.92F);
    }
    return __builtin_powf((c + 0.055F) * (1.0F / 1.055F), 2.4F);
}

/// @brief Convert one packed `32`-bit pixel or `64`-bit half-float pixel into linear `RGBA`.
/// @param packed Low `32`-bit packed pixel word.
/// @param format Source pixel format tag.
/// @param highHalf Packed upper `32`-bit word (`B`/`A` half-floats) for `Rgba16Float`.
/// @return Decoded linear-light `RGBA` colour.
/// @satisfies TEM-001-03
[[nodiscard]] inline LinearRgba decodePixelToLinear(
    uint32_t packed, PixelFormat format, uint32_t highHalf = 0U) noexcept
{
    if (format == PixelFormat::Rgb10A2Linear) {
        const float inv10 { 1.0F / 1023.0F };
        const float inv2 { 1.0F / 3.0F };
        return LinearRgba {
            static_cast<float>(packed & 0x3FFU) * inv10,
            static_cast<float>((packed >> 10U) & 0x3FFU) * inv10,
            static_cast<float>((packed >> 20U) & 0x3FFU) * inv10,
            static_cast<float>((packed >> 30U) & 0x3U) * inv2,
        };
    }
    if (format == PixelFormat::Rgba16Float) {
        return LinearRgba {
            halfToFloat(static_cast<uint16_t>(packed & 0xFFFFU)),
            halfToFloat(static_cast<uint16_t>((packed >> 16U) & 0xFFFFU)),
            halfToFloat(static_cast<uint16_t>(highHalf & 0xFFFFU)),
            clampLinearUnit(halfToFloat(static_cast<uint16_t>((highHalf >> 16U) & 0xFFFFU))),
        };
    }
    const float inv8 { 1.0F / 255.0F };
    const float c0 { static_cast<float>(packed & 0xFFU) * inv8 };
    const float c1 { static_cast<float>((packed >> 8U) & 0xFFU) * inv8 };
    const float c2 { static_cast<float>((packed >> 16U) & 0xFFU) * inv8 };
    const float a { static_cast<float>((packed >> 24U) & 0xFFU) * inv8 };
    if (format == PixelFormat::Rgba8Linear) {
        return LinearRgba { c0, c1, c2, a };
    }
    if (format == PixelFormat::Bgrx32Srgb) {
        return LinearRgba { srgbChannelToLinear(c2), srgbChannelToLinear(c1), srgbChannelToLinear(c0), 1.0F };
    }
    if (format == PixelFormat::Rgbx32Srgb) {
        return LinearRgba { srgbChannelToLinear(c0), srgbChannelToLinear(c1), srgbChannelToLinear(c2), 1.0F };
    }
    return LinearRgba { srgbChannelToLinear(c0), srgbChannelToLinear(c1), srgbChannelToLinear(c2), a };
}

/// @brief Composite premultiplied linear `src` over premultiplied linear `dst`.
/// @param src Incoming premultiplied linear pixel.
/// @param dst Existing premultiplied linear destination pixel.
/// @return Composited premultiplied linear pixel.
/// @satisfies TEM-001-03
[[nodiscard]] inline LinearRgba blendLinearOver(const LinearRgba& src, const LinearRgba& dst) noexcept
{
    const float srcA { clampLinearUnit(src.a) };
    const float invA { 1.0F - srcA };
    return LinearRgba {
        src.r + (dst.r * invA),
        src.g + (dst.g * invA),
        src.b + (dst.b * invA),
        srcA + (dst.a * invA),
    };
}

/// @brief Encode one linear channel into a monotonic `8`-bit `sRGB` code value using a lookup table.
/// @param linear Linear-light channel value.
/// @return Quantised `sRGB` byte in `[0, 255]`.
/// @satisfies TEM-001-04
[[nodiscard]] uint8_t encodeLinearChannelToSrgb8(float linear) noexcept;

/// @brief Encode one linear pixel into packed `RGBX32` `sRGB` format (`0xFF000000` opaque alpha).
/// @param colour Linear-light pixel.
/// @return Packed `32`-bit `RGBX32` word.
/// @satisfies TEM-001-04
[[nodiscard]] uint32_t encodeLinearToRgbx32(const LinearRgba& colour) noexcept;

/// @brief Encode one linear pixel into packed `BGRX32` `sRGB` format (`0xFF000000` opaque alpha).
/// @param colour Linear-light pixel.
/// @return Packed `32`-bit `BGRX32` word.
/// @satisfies TEM-001-04
[[nodiscard]] uint32_t encodeLinearToBgrx32(const LinearRgba& colour) noexcept;

/// @brief Encode one linear pixel into packed `10`-bit `RGB10A2` format.
/// @param colour Linear-light pixel.
/// @return Packed `32`-bit `RGB10A2` word.
/// @satisfies TEM-001-04
[[nodiscard]] uint32_t encodeLinearToRgb10A2(const LinearRgba& colour) noexcept;

/// @brief Encode one linear pixel into display-encoded `RGBA8` bytes.
/// @param colour Linear-light pixel.
/// @return Quantised `RGBA8` pixel struct.
/// @satisfies TEM-001-04
[[nodiscard]] Rgba8 encodeLinearToRgba8(const LinearRgba& colour) noexcept;

/// @brief Encode one linear pixel into packed `64`-bit IEEE-754 binary16 `RGBA16F` format.
/// @param colour Linear-light pixel (preserves finite high-dynamic-range colour channels; clamps alpha to `[0, 1]`).
/// @return Packed `64`-bit `RGBA16F` value (`R`/`G` in low `32` bits, `B`/`A` in high `32` bits).
/// @satisfies TEM-001-04
[[nodiscard]] uint64_t encodeLinearToRgba16Float(const LinearRgba& colour) noexcept;

/// @brief Encode one linear pixel into the requested `32`-bit packed `PixelFormat`.
/// @param colour Linear-light pixel.
/// @param format Destination pixel format.
/// @return Packed `32`-bit word matching `format` (low `32` bits for `Rgba16Float`).
/// @satisfies TEM-001-04
[[nodiscard]] uint32_t encodeLinearToFormat(const LinearRgba& colour, PixelFormat format) noexcept;

} // namespace temeraire
