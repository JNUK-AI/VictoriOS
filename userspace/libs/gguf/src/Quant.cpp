// REQ-007, REQ-009, REQ-010, REQ-011 / GGUF-003.
#include "gguf/Quant.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace gguf {

namespace {

/// @brief Unpacks the 6-bit scale and minimum for sub-block `j` in a `Q4_K` super-block.
/// @details Matches the canonical GGML `get_scale_min_k4` bit-packing layout (`GGUF v3`).
/// @param[in] index Sub-block index in `[0, 7]`.
/// @param[in] scales Packed 12-byte `scales` array from `BlockQ4K`.
/// @param[out] scaleOut Unpacked 6-bit scale value.
/// @param[out] minOut Unpacked 6-bit minimum value.
/// @throws None (noexcept).
/// @satisfies GGUF-003-02
void unpackScaleMinK4(int index, const std::uint8_t scales[12], std::uint8_t& scaleOut, std::uint8_t& minOut) noexcept
{
    if (index < 4) {
        scaleOut = static_cast<std::uint8_t>(scales[index] & 63U);
        minOut   = static_cast<std::uint8_t>(scales[index + 4] & 63U);
    } else {
        scaleOut = static_cast<std::uint8_t>(
            (scales[index + 4] & 0x0FU) | ((static_cast<unsigned int>(scales[index - 4]) >> 6U) << 4U));
        minOut = static_cast<std::uint8_t>((static_cast<unsigned int>(scales[index + 4]) >> 4U)
            | ((static_cast<unsigned int>(scales[index]) >> 6U) << 4U));
    }
}

} // namespace

/// @satisfies GGUF-003-02
float fp16ToFloat32(std::uint16_t bits) noexcept
{
    const std::uint32_t sign = (static_cast<std::uint32_t>(bits & 0x8000U)) << 16U;
    std::uint32_t exponent   = (static_cast<unsigned int>(bits) >> 10U) & 0x1FU;
    std::uint32_t mantissa   = bits & 0x03FFU;

    if (exponent == 0) {
        if (mantissa == 0)
            return std::bit_cast<float>(sign);
        // Normalize subnormal binary16 value into binary32.
        exponent = 1;
        while ((mantissa & 0x0400U) == 0) {
            mantissa <<= 1U;
            --exponent;
        }
        mantissa &= 0x03FFU;
        const std::uint32_t exp32 = (exponent + (127U - 15U)) << 23U;
        return std::bit_cast<float>(sign | exp32 | (mantissa << 13U));
    }

    if (exponent == 31) {
        // Infinity or NaN.
        return std::bit_cast<float>(sign | 0x7F800000U | (mantissa << 13U));
    }

    const std::uint32_t exp32 = (exponent + (127U - 15U)) << 23U;
    return std::bit_cast<float>(sign | exp32 | (mantissa << 13U));
}

/// @satisfies GGUF-003-02
std::uint16_t float32ToFp16(float value) noexcept
{
    const std::uint32_t fBits   = std::bit_cast<std::uint32_t>(value);
    const std::uint16_t sign    = static_cast<std::uint16_t>((fBits >> 16U) & 0x8000U);
    const std::uint32_t absBits = fBits & 0x7FFFFFFFU;

    // NaN or Infinity.
    if (absBits >= 0x7F800000U) {
        if (absBits > 0x7F800000U)
            return static_cast<std::uint16_t>(sign | 0x7E00U); // Quiet NaN.
        return static_cast<std::uint16_t>(sign | 0x7C00U); // +/- Infinity.
    }

    // Overflow beyond largest finite binary16 (65504.0).
    if (absBits > 0x477FE000U)
        return static_cast<std::uint16_t>(sign | 0x7C00U);

    // Subnormal or underflow in binary16.
    if (absBits < 0x38800000U) {
        if (absBits < 0x33000000U)
            return sign; // Underflow to signed zero.
        const std::uint32_t exp   = (absBits >> 23U) & 0xFFU;
        const std::uint32_t shift = 113U - exp;
        const std::uint32_t sig   = (absBits & 0x007FFFFFU) | 0x00800000U;
        const std::uint32_t rounded
            = (sig + (1U << (shift + 12U)) - 1U + ((sig >> (shift + 13U)) & 1U)) >> (shift + 13U);
        return static_cast<std::uint16_t>(
            static_cast<unsigned int>(sign) | static_cast<unsigned int>(static_cast<std::uint16_t>(rounded)));
    }

    const std::uint32_t hExp  = ((absBits >> 23U) - 112U) << 10U;
    const std::uint32_t hMant = (absBits >> 13U) & 0x03FFU;
    const std::uint32_t rem   = absBits & 0x1FFFU;
    std::uint32_t result      = sign | hExp | hMant;
    // Round-to-nearest-even at bit 12.
    if ((rem > 0x1000U) || ((rem == 0x1000U) && ((result & 1U) != 0U)))
        ++result;
    return static_cast<std::uint16_t>(result);
}

/// @satisfies GGUF-003-02
void quantizeQ40(std::span<const float, q40BlockElements> input, BlockQ40& block) noexcept
{
    float amax   = 0.0F;
    float maxVal = 0.0F;
    for (std::size_t i = 0; i < q40BlockElements; ++i) {
        const float v = std::isfinite(input[i]) ? input[i] : 0.0F;
        const float a = std::fabs(v);
        if (a > amax) {
            amax   = a;
            maxVal = v;
        }
    }

    const float d  = maxVal / -8.0F;
    const float id = (std::fabs(d) > 0.0F) ? (1.0F / d) : 0.0F;
    block.d        = float32ToFp16(d);

    for (std::size_t i = 0; i < q40BlockElements / 2; ++i) {
        const float v0  = std::isfinite(input[i]) ? input[i] : 0.0F;
        const float v1  = std::isfinite(input[i + q40BlockElements / 2]) ? input[i + q40BlockElements / 2] : 0.0F;
        const float q0f = std::clamp(v0 * id + 8.5F, 0.0F, 15.0F);
        const float q1f = std::clamp(v1 * id + 8.5F, 0.0F, 15.0F);
        const auto q0   = static_cast<std::uint8_t>(q0f);
        const auto q1   = static_cast<std::uint8_t>(q1f);
        block.qs[i]     = static_cast<std::uint8_t>(
            static_cast<unsigned int>(q0) | static_cast<std::uint8_t>(static_cast<unsigned int>(q1) << 4U));
    }
}

/// @satisfies GGUF-003-02
void dequantizeQ40(const BlockQ40& block, std::span<float, q40BlockElements> output) noexcept
{
    const float d = fp16ToFloat32(block.d);
    for (std::size_t i = 0; i < q40BlockElements / 2; ++i) {
        const int x0                     = static_cast<int>(block.qs[i] & 0x0FU) - 8;
        const int x1                     = static_cast<int>(static_cast<unsigned int>(block.qs[i]) >> 4U) - 8;
        output[i]                        = static_cast<float>(x0) * d;
        output[i + q40BlockElements / 2] = static_cast<float>(x1) * d;
    }
}

/// @satisfies GGUF-003-02
void quantizeQ80(std::span<const float, q80BlockElements> input, BlockQ80& block) noexcept
{
    float amax = 0.0F;
    for (std::size_t i = 0; i < q80BlockElements; ++i) {
        const float v = std::isfinite(input[i]) ? input[i] : 0.0F;
        amax          = std::max(amax, std::fabs(v));
    }

    const float d  = amax / 127.0F;
    const float id = (std::fabs(d) > 0.0F) ? (1.0F / d) : 0.0F;
    block.d        = float32ToFp16(d);

    for (std::size_t i = 0; i < q80BlockElements; ++i) {
        const float v      = std::isfinite(input[i]) ? input[i] : 0.0F;
        const float scaled = std::clamp(v * id, -127.0F, 127.0F);
        block.qs[i]        = static_cast<std::int8_t>(std::lrintf(scaled));
    }
}

/// @satisfies GGUF-003-02
void dequantizeQ80(const BlockQ80& block, std::span<float, q80BlockElements> output) noexcept
{
    const float d = fp16ToFloat32(block.d);
    for (std::size_t i = 0; i < q80BlockElements; ++i)
        output[i] = d * static_cast<float>(block.qs[i]);
}

/// @satisfies GGUF-003-02
void dequantizeQ4K(const BlockQ4K& block, std::span<float, superBlockElements> output) noexcept
{
    const float d       = fp16ToFloat32(block.d);
    const float minBase = fp16ToFloat32(block.dmin);

    const std::uint8_t* q = block.qs;
    std::size_t outIdx    = 0;
    int subBlock          = 0;

    for (int j = 0; j < 256; j += 64) {
        std::uint8_t sc = 0;
        std::uint8_t m  = 0;
        unpackScaleMinK4(subBlock + 0, block.scales, sc, m);
        const float d1 = d * static_cast<float>(sc);
        const float m1 = minBase * static_cast<float>(m);

        unpackScaleMinK4(subBlock + 1, block.scales, sc, m);
        const float d2 = d * static_cast<float>(sc);
        const float m2 = minBase * static_cast<float>(m);

        for (int lane = 0; lane < 32; ++lane)
            output[outIdx++] = d1 * static_cast<float>(q[lane] & 0x0FU) - m1;
        for (int lane = 0; lane < 32; ++lane)
            output[outIdx++] = d2 * static_cast<float>(static_cast<unsigned int>(q[lane]) >> 4U) - m2;

        q += 32;
        subBlock += 2;
    }
}

/// @satisfies GGUF-003-02
void dequantizeQ5K(const BlockQ5K& block, std::span<float, superBlockElements> output) noexcept
{
    const float d       = fp16ToFloat32(block.d);
    const float minBase = fp16ToFloat32(block.dmin);

    const std::uint8_t* ql = block.qs;
    const std::uint8_t* qh = block.qh;
    std::size_t outIdx     = 0;
    int subBlock           = 0;
    std::uint8_t u1        = 1;
    std::uint8_t u2        = 2;

    for (int j = 0; j < 256; j += 64) {
        std::uint8_t sc = 0;
        std::uint8_t m  = 0;
        unpackScaleMinK4(subBlock + 0, block.scales, sc, m);
        const float d1 = d * static_cast<float>(sc);
        const float m1 = minBase * static_cast<float>(m);

        unpackScaleMinK4(subBlock + 1, block.scales, sc, m);
        const float d2 = d * static_cast<float>(sc);
        const float m2 = minBase * static_cast<float>(m);

        for (int lane = 0; lane < 32; ++lane) {
            const std::uint8_t q = static_cast<std::uint8_t>((ql[lane] & 0x0FU)
                + (((static_cast<unsigned int>(qh[lane]) & static_cast<unsigned int>(u1)) != 0U) ? 16U : 0U));
            output[outIdx++]     = d1 * static_cast<float>(q) - m1;
        }
        for (int lane = 0; lane < 32; ++lane) {
            const std::uint8_t q = static_cast<std::uint8_t>((static_cast<unsigned int>(ql[lane]) >> 4U)
                + (((static_cast<unsigned int>(qh[lane]) & static_cast<unsigned int>(u2)) != 0U) ? 16U : 0U));
            output[outIdx++]     = d2 * static_cast<float>(q) - m2;
        }

        ql += 32;
        subBlock += 2;
        u1 = static_cast<std::uint8_t>(static_cast<unsigned int>(u1) << 2U);
        u2 = static_cast<std::uint8_t>(static_cast<unsigned int>(u2) << 2U);
    }
}

/// @satisfies GGUF-003-02
void dequantizeQ6K(const BlockQ6K& block, std::span<float, superBlockElements> output) noexcept
{
    const float d          = fp16ToFloat32(block.d);
    const std::uint8_t* ql = block.ql;
    const std::uint8_t* qh = block.qh;
    const std::int8_t* sc  = block.scales;

    for (std::size_t n = 0; n < 256; n += 128) {
        for (std::size_t lane = 0; lane < 32; ++lane) {
            const std::size_t is = lane / 16;
            const std::int8_t q1
                = static_cast<signed char>(static_cast<std::int8_t>((ql[lane + 0] & 0x0FU)
                                               | (((static_cast<unsigned int>(qh[lane]) >> 0U) & 3U) << 4U))
                    - 32);
            const std::int8_t q2
                = static_cast<signed char>(static_cast<std::int8_t>((ql[lane + 32] & 0x0FU)
                                               | (((static_cast<unsigned int>(qh[lane]) >> 2U) & 3U) << 4U))
                    - 32);
            const std::int8_t q3
                = static_cast<signed char>(static_cast<std::int8_t>((static_cast<unsigned int>(ql[lane + 0]) >> 4U)
                                               | (((static_cast<unsigned int>(qh[lane]) >> 4U) & 3U) << 4U))
                    - 32);
            const std::int8_t q4
                = static_cast<signed char>(static_cast<std::int8_t>((static_cast<unsigned int>(ql[lane + 32]) >> 4U)
                                               | (((static_cast<unsigned int>(qh[lane]) >> 6U) & 3U) << 4U))
                    - 32);

            output[n + lane + 0]  = d * static_cast<float>(sc[is + 0]) * static_cast<float>(q1);
            output[n + lane + 32] = d * static_cast<float>(sc[is + 2]) * static_cast<float>(q2);
            output[n + lane + 64] = d * static_cast<float>(sc[is + 4]) * static_cast<float>(q3);
            output[n + lane + 96] = d * static_cast<float>(sc[is + 6]) * static_cast<float>(q4);
        }
        ql += 64;
        qh += 32;
        sc += 8;
    }
}

/// @satisfies GGUF-003-05
void dequantizeQ20(const BlockQ20& block, std::span<float, q20BlockElements> output) noexcept
{
    const float d = fp16ToFloat32(block.d);
    for (std::size_t j = 0; j < q20BlockElements; ++j) {
        const std::uint8_t byte = block.qs[j >> 2U];
        const auto shift        = static_cast<unsigned int>((j & 3U) * 2U);
        const int q             = static_cast<int>((static_cast<unsigned int>(byte) >> shift) & 0x03U);
        // GGML Q2_0 codebook: 00=-1, 01=0, 10=+1, 11=+2 scaled by FP16 d.
        output[j] = static_cast<float>(q - 1) * d;
    }
}

/// @satisfies GGUF-003-05
float bf16ToFloat32(std::uint16_t bits) noexcept
{
    return std::bit_cast<float>(static_cast<std::uint32_t>(bits) << 16U);
}

} // namespace gguf
