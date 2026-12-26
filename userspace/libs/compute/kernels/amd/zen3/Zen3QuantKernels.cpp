// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / COMP-002, COMP-003, COMP-005.
#include "amd/zen3/Zen3Kernels.hpp"

#include "generic/CoreKernels.hpp"
#include "gguf/Quant.hpp"
#include "gguf/Types.hpp"
#include "x86_64/generic/X8664Kernels.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>

#if defined(__x86_64__) || defined(_M_X64)
#include <cpuid.h>
#endif

#if defined(__AVX2__) && defined(__FMA__) && defined(__F16C__)
#include <immintrin.h>
#define HERALD_HAVE_AMD_ZEN3_AVX2 1
#else
#define HERALD_HAVE_AMD_ZEN3_AVX2 0
#endif

/// @brief Quantised batched matrix multiplication kernels.
namespace amd::zen3 {

#if HERALD_HAVE_AMD_ZEN3_AVX2

namespace {

/// @brief Horizontal sum of 8 packed floats in an AVX2 register.
/// @param[in] v 256-bit float vector.
/// @return Sum of all 8 lanes.
/// @throws None (noexcept).
[[nodiscard]] inline float hsum256Ps(__m256 v) noexcept
{
    __m128 lo   = _mm256_castps256_ps128(v);
    __m128 hi   = _mm256_extractf128_ps(v, 1);
    __m128 sum  = _mm_add_ps(lo, hi);
    __m128 shuf = _mm_shuffle_ps(sum, sum, _MM_SHUFFLE(2, 3, 0, 1));
    sum         = _mm_add_ps(sum, shuf);
    shuf        = _mm_movehl_ps(shuf, sum);
    sum         = _mm_add_ss(sum, shuf);
    return _mm_cvtss_f32(sum);
}

/// @brief Hardware F16C conversion of IEEE binary16 bits to binary32 float.
/// @param[in] bits Raw 16-bit IEEE binary16 value.
/// @return Converted `float`.
/// @throws None (noexcept).
[[nodiscard]] inline float f16ToF32(std::uint16_t bits) noexcept
{
    return _cvtsh_ss(bits);
}

/// @brief Unpacks a 6-bit `(scale, min)` pair from a `Q4_K`/`Q5_K` 12-byte scale table.
/// @param[in] index Sub-block index in `[0, 7]`.
/// @param[in] scales Packed 12-byte scale/min array.
/// @param[out] sc Unpacked 6-bit scale.
/// @param[out] m Unpacked 6-bit minimum.
/// @throws None (noexcept).
inline void unpackScaleMinK4(int index, const std::uint8_t scales[12], std::uint8_t& sc, std::uint8_t& m) noexcept
{
    if (index < 4) {
        sc = static_cast<std::uint8_t>(scales[index] & 63U);
        m  = static_cast<std::uint8_t>(scales[index + 4] & 63U);
    } else {
        sc = static_cast<std::uint8_t>((scales[index + 4] & 0x0FU) | ((scales[index - 4] >> 6) << 4));
        m  = static_cast<std::uint8_t>((scales[index + 4] >> 4) | ((scales[index] >> 6) << 4));
    }
}

/// @brief Converts 8 unsigned bytes from the low 64 bits of `x` to 8 AVX2 `float` lanes.
/// @param[in] x 128-bit register holding unsigned bytes in its low 64 bits.
/// @return 256-bit vector of 8 floats.
/// @throws None (noexcept).
[[nodiscard]] inline __m256 u8Low8ToF32(__m128i x) noexcept
{
    return _mm256_cvtepi32_ps(_mm256_cvtepu8_epi32(x));
}

/// @brief Converts 8 signed bytes from the low 64 bits of `x` to 8 AVX2 `float` lanes.
/// @param[in] x 128-bit register holding signed bytes in its low 64 bits.
/// @return 256-bit vector of 8 floats.
/// @throws None (noexcept).
[[nodiscard]] inline __m256 i8Low8ToF32(__m128i x) noexcept
{
    return _mm256_cvtepi32_ps(_mm256_cvtepi8_epi32(x));
}

/// @brief AVX2+FMA3 dot product of two contiguous float arrays.
/// @brief Context passed to row-parallel batched matrix multiplication.
/// @brief Minimum row count to dispatch worker threads.
inline constexpr std::size_t minParallelRows = 16;

struct MatMatCtx {
    float* dst; ///< Output buffer (`batch * rows`).
    const std::byte* weights; ///< Weight pointer.
    const float* x; ///< Input batch pointer (`batch * cols`).
    std::size_t rows; ///< Output row count.
    std::size_t cols; ///< Inner dimension.
    std::size_t batch; ///< Batch size.
    std::size_t blocksPerRow; ///< Blocks per row (unused for F32).
};

/// @brief Fused AVX2+FMA3+F16C `IQ4_XS` super-block dot product via `PSHUFB` LUT lookup.
/// @param[in] blk `IQ4_XS` super-block (136 bytes).
/// @param[in] v Activation slice of 256 floats.
/// @return Block dot product.
/// @throws None (noexcept).
[[nodiscard]] inline float dotBlockIQ4XSAvx2(const gguf::BlockIQ4XS& blk, const float* v) noexcept
{
    const float d = f16ToF32(blk.d);
    const __m128i lut
        = _mm_loadu_si128(static_cast<const __m128i*>(static_cast<const void*>(gguf::iq4NlValues.data())));
    const __m128i mask0F = _mm_set1_epi8(0x0F);
    float acc            = 0.0F;

    for (std::size_t ib = 0; ib < 8; ++ib) {
        const int ls = static_cast<int>(
            ((blk.scalesL[ib / 2] >> (4 * (ib % 2))) & 0x0FU) | (((blk.scalesH >> (2 * ib)) & 3U) << 4));
        const float dl       = d * static_cast<float>(ls - 32);
        const __m128i qBytes = _mm_loadu_si128(static_cast<const __m128i*>(static_cast<const void*>(blk.qs + ib * 16)));
        const __m128i loIdx  = _mm_and_si128(qBytes, mask0F);
        const __m128i hiIdx  = _mm_and_si128(_mm_srli_epi16(qBytes, 4), mask0F);
        const __m128i loVals = _mm_shuffle_epi8(lut, loIdx);
        const __m128i hiVals = _mm_shuffle_epi8(lut, hiIdx);

        const float* vb = v + ib * 32;
        __m256 bsum     = _mm256_mul_ps(_mm256_cvtepi32_ps(_mm256_cvtepi8_epi32(loVals)), _mm256_loadu_ps(vb + 0));
        bsum            = _mm256_fmadd_ps(
            _mm256_cvtepi32_ps(_mm256_cvtepi8_epi32(_mm_srli_si128(loVals, 8))), _mm256_loadu_ps(vb + 8), bsum);
        bsum = _mm256_fmadd_ps(_mm256_cvtepi32_ps(_mm256_cvtepi8_epi32(hiVals)), _mm256_loadu_ps(vb + 16), bsum);
        bsum = _mm256_fmadd_ps(
            _mm256_cvtepi32_ps(_mm256_cvtepi8_epi32(_mm_srli_si128(hiVals, 8))), _mm256_loadu_ps(vb + 24), bsum);
        acc += dl * hsum256Ps(bsum);
    }
    return acc;
}

/// @param[in] c Matrix multiplication context.
/// @param[in] xBase Encoded `t0 * c.cols + colOff + j` offset.
/// @param[in,out] acc Four-token accumulator pointer.
/// @throws None (noexcept).
void accumPairK4Avx2(const __m256* w8, const float* scales, const MatMatCtx& c, std::size_t xBase, float* acc) noexcept
{
    const std::size_t t0       = xBase / c.cols;
    const std::size_t colStart = xBase % c.cols;
    const std::size_t tn       = std::min<std::size_t>(4, c.batch - t0);
    for (std::size_t k = 0; k < tn; ++k) {
        const float* vlo = c.x + (t0 + k) * c.cols + colStart;
        const float* vhi = vlo + 32;
        const __m256 xl0 = _mm256_loadu_ps(vlo + 0), xl1 = _mm256_loadu_ps(vlo + 8);
        const __m256 xl2 = _mm256_loadu_ps(vlo + 16), xl3 = _mm256_loadu_ps(vlo + 24);
        const __m256 xh0 = _mm256_loadu_ps(vhi + 0), xh1 = _mm256_loadu_ps(vhi + 8);
        const __m256 xh2 = _mm256_loadu_ps(vhi + 16), xh3 = _mm256_loadu_ps(vhi + 24);

        const __m256 qvLo = _mm256_fmadd_ps(
            w8[3], xl3, _mm256_fmadd_ps(w8[2], xl2, _mm256_fmadd_ps(w8[1], xl1, _mm256_mul_ps(w8[0], xl0))));
        const __m256 svLo = _mm256_add_ps(_mm256_add_ps(xl0, xl1), _mm256_add_ps(xl2, xl3));
        const __m256 qvHi = _mm256_fmadd_ps(
            w8[7], xh3, _mm256_fmadd_ps(w8[6], xh2, _mm256_fmadd_ps(w8[5], xh1, _mm256_mul_ps(w8[4], xh0))));
        const __m256 svHi = _mm256_add_ps(_mm256_add_ps(xh0, xh1), _mm256_add_ps(xh2, xh3));
        acc[k] += scales[0] * hsum256Ps(qvLo) - scales[1] * hsum256Ps(svLo);
        acc[k] += scales[2] * hsum256Ps(qvHi) - scales[3] * hsum256Ps(svHi);
    }
}

/// @brief Accumulates one Q4_K super-block across up to 4 batch tokens using AVX2+FMA3.
/// @param[in] blk Decoded Q4_K super-block.
/// @param[in] c Matrix multiplication context.
/// @param[in] colOff Column offset of the block.
/// @param[in] t0 Starting batch token index.
/// @param[in,out] acc Four-token accumulator pointer.
/// @throws None (noexcept).
void accumBlockQ4KBatch4(
    const gguf::BlockQ4K& blk, const MatMatCtx& c, std::size_t colOff, std::size_t t0, float* acc) noexcept
{
    const __m256i mask0F   = _mm256_set1_epi8(0x0F);
    const float d          = f16ToF32(blk.d);
    const float dmin       = f16ToF32(blk.dmin);
    const std::uint8_t* qs = blk.qs;
    for (int subBlock = 0; subBlock < 8; subBlock += 2, qs += 32) {
        std::uint8_t sc0 = 0;
        std::uint8_t m0  = 0;
        std::uint8_t sc1 = 0;
        std::uint8_t m1  = 0;
        unpackScaleMinK4(subBlock + 0, blk.scales, sc0, m0);
        unpackScaleMinK4(subBlock + 1, blk.scales, sc1, m1);
        const __m256i raw   = _mm256_loadu_si256(static_cast<const __m256i*>(static_cast<const void*>(qs)));
        const __m256i loAll = _mm256_and_si256(raw, mask0F);
        const __m256i hiAll = _mm256_and_si256(_mm256_srli_epi16(raw, 4), mask0F);

        const __m128i lo0 = _mm256_castsi256_si128(loAll), lo1 = _mm256_extracti128_si256(loAll, 1);
        const __m128i hi0 = _mm256_castsi256_si128(hiAll), hi1 = _mm256_extracti128_si256(hiAll, 1);
        const __m256 w8[8] { u8Low8ToF32(lo0), u8Low8ToF32(_mm_srli_si128(lo0, 8)), u8Low8ToF32(lo1),
            u8Low8ToF32(_mm_srli_si128(lo1, 8)), u8Low8ToF32(hi0), u8Low8ToF32(_mm_srli_si128(hi0, 8)),
            u8Low8ToF32(hi1), u8Low8ToF32(_mm_srli_si128(hi1, 8)) };
        const float scales[4] { d * static_cast<float>(sc0), dmin * static_cast<float>(m0), d * static_cast<float>(sc1),
            dmin * static_cast<float>(m1) };
        accumPairK4Avx2(w8, scales, c, t0 * c.cols + colOff + static_cast<std::size_t>(subBlock / 2) * 64, acc);
    }
}

/// @brief Accumulates one Q5_K super-block across up to 4 batch tokens using AVX2+FMA3.
/// @param[in] blk Decoded Q5_K super-block.
/// @param[in] c Matrix multiplication context.
/// @param[in] colOff Column offset of the block.
/// @param[in] t0 Starting batch token index.
/// @param[in,out] acc Four-token accumulator pointer.
/// @throws None (noexcept).
void accumBlockQ5KBatch4(
    const gguf::BlockQ5K& blk, const MatMatCtx& c, std::size_t colOff, std::size_t t0, float* acc) noexcept
{
    const __m256i mask0F   = _mm256_set1_epi8(0x0F);
    const __m256i mask1    = _mm256_set1_epi8(1);
    const float d          = f16ToF32(blk.d);
    const float dmin       = f16ToF32(blk.dmin);
    const __m256i rawH     = _mm256_loadu_si256(static_cast<const __m256i*>(static_cast<const void*>(blk.qh)));
    const std::uint8_t* ql = blk.qs;
    for (int subBlock = 0; subBlock < 8; subBlock += 2, ql += 32) {
        std::uint8_t sc0 = 0;
        std::uint8_t m0  = 0;
        std::uint8_t sc1 = 0;
        std::uint8_t m1  = 0;
        unpackScaleMinK4(subBlock + 0, blk.scales, sc0, m0);
        unpackScaleMinK4(subBlock + 1, blk.scales, sc1, m1);
        const __m256i rawL  = _mm256_loadu_si256(static_cast<const __m256i*>(static_cast<const void*>(ql)));
        const __m256i hbLo  = _mm256_slli_epi16(_mm256_and_si256(_mm256_srli_epi16(rawH, subBlock), mask1), 4);
        const __m256i hbHi  = _mm256_slli_epi16(_mm256_and_si256(_mm256_srli_epi16(rawH, subBlock + 1), mask1), 4);
        const __m256i loAll = _mm256_or_si256(_mm256_and_si256(rawL, mask0F), hbLo);
        const __m256i hiAll = _mm256_or_si256(_mm256_and_si256(_mm256_srli_epi16(rawL, 4), mask0F), hbHi);

        const __m128i lo0 = _mm256_castsi256_si128(loAll), lo1 = _mm256_extracti128_si256(loAll, 1);
        const __m128i hi0 = _mm256_castsi256_si128(hiAll), hi1 = _mm256_extracti128_si256(hiAll, 1);
        const __m256 w8[8] { u8Low8ToF32(lo0), u8Low8ToF32(_mm_srli_si128(lo0, 8)), u8Low8ToF32(lo1),
            u8Low8ToF32(_mm_srli_si128(lo1, 8)), u8Low8ToF32(hi0), u8Low8ToF32(_mm_srli_si128(hi0, 8)),
            u8Low8ToF32(hi1), u8Low8ToF32(_mm_srli_si128(hi1, 8)) };
        const float scales[4] { d * static_cast<float>(sc0), dmin * static_cast<float>(m0), d * static_cast<float>(sc1),
            dmin * static_cast<float>(m1) };
        accumPairK4Avx2(w8, scales, c, t0 * c.cols + colOff + static_cast<std::size_t>(subBlock / 2) * 64, acc);
    }
}

/// @brief Accumulates four 16-element Q6_K sub-blocks across up to 4 batch tokens using AVX2+FMA3.
/// @param[in] qh Four 16-byte packed 6-bit quantised weight vectors.
/// @param[in] scales Four pre-multiplied sub-block scales.
/// @param[in] c Matrix multiplication context.
/// @param[in] xBase Encoded `t0 * c.cols + off` offset.
/// @param[in,out] acc Four-token accumulator pointer.
/// @throws None (noexcept).
void accumQ6KQuadAvx2(
    const __m128i qh[4], const float scales[4], const MatMatCtx& c, std::size_t xBase, float* acc) noexcept
{
    const std::size_t t0   = xBase / c.cols;
    const std::size_t off  = xBase % c.cols;
    const std::size_t tn   = std::min<std::size_t>(4, c.batch - t0);
    const __m256 thirtyTwo = _mm256_set1_ps(32.0F);
    const __m256 w1a       = _mm256_sub_ps(u8Low8ToF32(qh[0]), thirtyTwo);
    const __m256 w1b       = _mm256_sub_ps(u8Low8ToF32(_mm_srli_si128(qh[0], 8)), thirtyTwo);
    const __m256 w2a       = _mm256_sub_ps(u8Low8ToF32(qh[1]), thirtyTwo);
    const __m256 w2b       = _mm256_sub_ps(u8Low8ToF32(_mm_srli_si128(qh[1], 8)), thirtyTwo);
    const __m256 w3a       = _mm256_sub_ps(u8Low8ToF32(qh[2]), thirtyTwo);
    const __m256 w3b       = _mm256_sub_ps(u8Low8ToF32(_mm_srli_si128(qh[2], 8)), thirtyTwo);
    const __m256 w4a       = _mm256_sub_ps(u8Low8ToF32(qh[3]), thirtyTwo);
    const __m256 w4b       = _mm256_sub_ps(u8Low8ToF32(_mm_srli_si128(qh[3], 8)), thirtyTwo);
    for (std::size_t k = 0; k < tn; ++k) {
        const float* xp = c.x + (t0 + k) * c.cols + off;
        const __m256 a1 = _mm256_fmadd_ps(w1b, _mm256_loadu_ps(xp + 8), _mm256_mul_ps(w1a, _mm256_loadu_ps(xp + 0)));
        const __m256 a2 = _mm256_fmadd_ps(w2b, _mm256_loadu_ps(xp + 40), _mm256_mul_ps(w2a, _mm256_loadu_ps(xp + 32)));
        const __m256 a3 = _mm256_fmadd_ps(w3b, _mm256_loadu_ps(xp + 72), _mm256_mul_ps(w3a, _mm256_loadu_ps(xp + 64)));
        const __m256 a4 = _mm256_fmadd_ps(w4b, _mm256_loadu_ps(xp + 104), _mm256_mul_ps(w4a, _mm256_loadu_ps(xp + 96)));
        acc[k] += scales[0] * hsum256Ps(a1) + scales[1] * hsum256Ps(a2) + scales[2] * hsum256Ps(a3)
            + scales[3] * hsum256Ps(a4);
    }
}

/// @brief Accumulates one 128-element Q6_K half-block across up to 4 batch tokens using AVX2+FMA3.
/// @param[in] blk Decoded Q6_K super-block.
/// @param[in] part Part index (`0` or `1`).
/// @param[in] c Matrix multiplication context.
/// @param[in] xBase Encoded `t0 * c.cols + colOff` offset.
/// @param[in,out] acc Four-token accumulator pointer.
/// @throws None (noexcept).
void accumHalfQ6KAvx2(
    const gguf::BlockQ6K& blk, std::size_t part, const MatMatCtx& c, std::size_t xBase, float* acc) noexcept
{
    const __m256i mask0F   = _mm256_set1_epi8(0x0F);
    const __m256i mask03   = _mm256_set1_epi8(0x03);
    const float d          = f16ToF32(blk.d);
    const std::uint8_t* ql = blk.ql + part * 64;
    const std::uint8_t* qh = blk.qh + part * 32;
    const std::int8_t* sc  = blk.scales + part * 8;
    const __m256i rawL0    = _mm256_loadu_si256(static_cast<const __m256i*>(static_cast<const void*>(ql)));
    const __m256i rawL1    = _mm256_loadu_si256(static_cast<const __m256i*>(static_cast<const void*>(ql + 32)));
    const __m256i rawH     = _mm256_loadu_si256(static_cast<const __m256i*>(static_cast<const void*>(qh)));
    const __m256i q1All
        = _mm256_or_si256(_mm256_and_si256(rawL0, mask0F), _mm256_slli_epi16(_mm256_and_si256(rawH, mask03), 4));
    const __m256i q2All = _mm256_or_si256(
        _mm256_and_si256(rawL1, mask0F), _mm256_slli_epi16(_mm256_and_si256(_mm256_srli_epi16(rawH, 2), mask03), 4));
    const __m256i q3All = _mm256_or_si256(_mm256_and_si256(_mm256_srli_epi16(rawL0, 4), mask0F),
        _mm256_slli_epi16(_mm256_and_si256(_mm256_srli_epi16(rawH, 4), mask03), 4));
    const __m256i q4All = _mm256_or_si256(_mm256_and_si256(_mm256_srli_epi16(rawL1, 4), mask0F),
        _mm256_slli_epi16(_mm256_and_si256(_mm256_srli_epi16(rawH, 6), mask03), 4));
    for (std::size_t half = 0; half < 2; ++half) {
        const __m128i lanes[4] {
            (half == 0) ? _mm256_castsi256_si128(q1All) : _mm256_extracti128_si256(q1All, 1),
            (half == 0) ? _mm256_castsi256_si128(q2All) : _mm256_extracti128_si256(q2All, 1),
            (half == 0) ? _mm256_castsi256_si128(q3All) : _mm256_extracti128_si256(q3All, 1),
            (half == 0) ? _mm256_castsi256_si128(q4All) : _mm256_extracti128_si256(q4All, 1),
        };
        const float scales[4] { d * static_cast<float>(sc[half + 0]), d * static_cast<float>(sc[half + 2]),
            d * static_cast<float>(sc[half + 4]), d * static_cast<float>(sc[half + 6]) };
        accumQ6KQuadAvx2(lanes, scales, c, xBase + part * 128 + half * 16, acc);
    }
}

/// @brief Accumulates one Q6_K super-block across up to 4 batch tokens using AVX2+FMA3.
/// @param[in] blk Decoded Q6_K super-block.
/// @param[in] c Matrix multiplication context.
/// @param[in] colOff Column offset of the super-block.
/// @param[in] t0 Starting batch token index.
/// @param[in,out] acc Four-token accumulator pointer.
/// @throws None (noexcept).
void accumBlockQ6KBatch4(
    const gguf::BlockQ6K& blk, const MatMatCtx& c, std::size_t colOff, std::size_t t0, float* acc) noexcept
{
    accumHalfQ6KAvx2(blk, 0, c, t0 * c.cols + colOff, acc);
    accumHalfQ6KAvx2(blk, 1, c, t0 * c.cols + colOff, acc);
}

/// @brief Accumulates one Q8_0 block across up to 4 batch tokens using AVX2+FMA3.
/// @param[in] blk Decoded Q8_0 block.
/// @param[in] c Matrix multiplication context.
/// @param[in] colOff Column offset of the block.
/// @param[in] t0 Starting batch token index.
/// @param[in,out] acc Four-token accumulator pointer.
/// @throws None (noexcept).
void accumBlockQ80Batch4(
    const gguf::BlockQ80& blk, const MatMatCtx& c, std::size_t colOff, std::size_t t0, float* acc) noexcept
{
    const std::size_t tn = std::min<std::size_t>(4, c.batch - t0);
    const float d        = f16ToF32(blk.d);
    const __m128i lo     = _mm_loadu_si128(static_cast<const __m128i*>(static_cast<const void*>(blk.qs)));
    const __m128i hi     = _mm_loadu_si128(static_cast<const __m128i*>(static_cast<const void*>(blk.qs + 16)));

    const __m256 w0 = i8Low8ToF32(lo), w1 = i8Low8ToF32(_mm_srli_si128(lo, 8));
    const __m256 w2 = i8Low8ToF32(hi), w3 = i8Low8ToF32(_mm_srli_si128(hi, 8));
    for (std::size_t k = 0; k < tn; ++k) {
        const float* xp = c.x + (t0 + k) * c.cols + colOff;
        const __m256 bv = _mm256_fmadd_ps(w3, _mm256_loadu_ps(xp + 24),
            _mm256_fmadd_ps(w2, _mm256_loadu_ps(xp + 16),
                _mm256_fmadd_ps(w1, _mm256_loadu_ps(xp + 8), _mm256_mul_ps(w0, _mm256_loadu_ps(xp + 0)))));
        acc[k] += d * hsum256Ps(bv);
    }
}

/// @brief Worker callback for AVX2 batched Q4_K matrix multiplication.
/// @param[in] begin First row index.
/// @param[in] end One-past-last row index.
/// @param[in] raw Opaque pointer to `MatMatCtx`.
/// @throws None (noexcept).
void matMatQ4KWorker(std::size_t begin, std::size_t end, const void* raw) noexcept
{
    const MatMatCtx* c         = static_cast<const MatMatCtx*>(raw);
    const std::size_t rowBytes = c->blocksPerRow * gguf::q4KBlockBytes;
    for (std::size_t r = begin; r < end; ++r) {
        const std::byte* rowPtr = c->weights + r * rowBytes;
        for (std::size_t t0 = 0; t0 < c->batch; t0 += 4) {
            const std::size_t tn = std::min<std::size_t>(4, c->batch - t0);
            std::array<float, 4> acc { 0.0F, 0.0F, 0.0F, 0.0F };
            for (std::size_t b = 0; b < c->blocksPerRow; ++b) {
                gguf::BlockQ4K blk {};
                std::memcpy(&blk, rowPtr + b * gguf::q4KBlockBytes, sizeof(blk));
                accumBlockQ4KBatch4(blk, *c, b * gguf::superBlockElements, t0, acc.data());
            }
            for (std::size_t k = 0; k < tn; ++k) {
                c->dst[(t0 + k) * c->rows + r] = acc[k];
            }
        }
    }
}

/// @brief Worker callback for AVX2 batched Q5_K matrix multiplication.
/// @param[in] begin First row index.
/// @param[in] end One-past-last row index.
/// @param[in] raw Opaque pointer to `MatMatCtx`.
/// @throws None (noexcept).
void matMatQ5KWorker(std::size_t begin, std::size_t end, const void* raw) noexcept
{
    const MatMatCtx* c         = static_cast<const MatMatCtx*>(raw);
    const std::size_t rowBytes = c->blocksPerRow * gguf::q5KBlockBytes;
    for (std::size_t r = begin; r < end; ++r) {
        const std::byte* rowPtr = c->weights + r * rowBytes;
        for (std::size_t t0 = 0; t0 < c->batch; t0 += 4) {
            const std::size_t tn = std::min<std::size_t>(4, c->batch - t0);
            std::array<float, 4> acc { 0.0F, 0.0F, 0.0F, 0.0F };
            for (std::size_t b = 0; b < c->blocksPerRow; ++b) {
                gguf::BlockQ5K blk {};
                std::memcpy(&blk, rowPtr + b * gguf::q5KBlockBytes, sizeof(blk));
                accumBlockQ5KBatch4(blk, *c, b * gguf::superBlockElements, t0, acc.data());
            }
            for (std::size_t k = 0; k < tn; ++k) {
                c->dst[(t0 + k) * c->rows + r] = acc[k];
            }
        }
    }
}

/// @brief Worker callback for AVX2 batched Q6_K matrix multiplication.
/// @param[in] begin First row index.
/// @param[in] end One-past-last row index.
/// @param[in] raw Opaque pointer to `MatMatCtx`.
/// @throws None (noexcept).
void matMatQ6KWorker(std::size_t begin, std::size_t end, const void* raw) noexcept
{
    const MatMatCtx* c         = static_cast<const MatMatCtx*>(raw);
    const std::size_t rowBytes = c->blocksPerRow * gguf::q6KBlockBytes;
    for (std::size_t r = begin; r < end; ++r) {
        const std::byte* rowPtr = c->weights + r * rowBytes;
        for (std::size_t t0 = 0; t0 < c->batch; t0 += 4) {
            const std::size_t tn = std::min<std::size_t>(4, c->batch - t0);
            std::array<float, 4> acc { 0.0F, 0.0F, 0.0F, 0.0F };
            for (std::size_t b = 0; b < c->blocksPerRow; ++b) {
                gguf::BlockQ6K blk {};
                std::memcpy(&blk, rowPtr + b * gguf::q6KBlockBytes, sizeof(blk));
                accumBlockQ6KBatch4(blk, *c, b * gguf::superBlockElements, t0, acc.data());
            }
            for (std::size_t k = 0; k < tn; ++k) {
                c->dst[(t0 + k) * c->rows + r] = acc[k];
            }
        }
    }
}

/// @brief Worker callback for AVX2 batched Q8_0 matrix multiplication.
/// @param[in] begin First row index.
/// @param[in] end One-past-last row index.
/// @param[in] raw Opaque pointer to `MatMatCtx`.
/// @throws None (noexcept).
void matMatQ80Worker(std::size_t begin, std::size_t end, const void* raw) noexcept
{
    const MatMatCtx* c         = static_cast<const MatMatCtx*>(raw);
    const std::size_t rowBytes = c->blocksPerRow * gguf::q80BlockBytes;
    for (std::size_t r = begin; r < end; ++r) {
        const std::byte* rowPtr = c->weights + r * rowBytes;
        for (std::size_t t0 = 0; t0 < c->batch; t0 += 4) {
            const std::size_t tn = std::min<std::size_t>(4, c->batch - t0);
            std::array<float, 4> acc { 0.0F, 0.0F, 0.0F, 0.0F };
            for (std::size_t b = 0; b < c->blocksPerRow; ++b) {
                gguf::BlockQ80 blk {};
                std::memcpy(&blk, rowPtr + b * gguf::q80BlockBytes, sizeof(blk));
                accumBlockQ80Batch4(blk, *c, b * gguf::q80BlockElements, t0, acc.data());
            }
            for (std::size_t k = 0; k < tn; ++k) {
                c->dst[(t0 + k) * c->rows + r] = acc[k];
            }
        }
    }
}

/// @brief Runs online-softmax AVX2+FMA3 causal GQA for a single query head.
/// @param[in] c GQA dispatch context.
/// @param[in] qh Query head pointer.

/// @param[in] a First float pointer.
/// @param[in] b Second float pointer.
/// @param[in] count Element count.
/// @return Inner product.
/// @throws None (noexcept).
[[nodiscard]] inline float dotF32Avx2(const float* a, const float* b, std::size_t count) noexcept
{
    __m256 acc0   = _mm256_setzero_ps();
    __m256 acc1   = _mm256_setzero_ps();
    std::size_t i = 0;
    for (; i + 16 <= count; i += 16) {
        acc0 = _mm256_fmadd_ps(_mm256_loadu_ps(a + i), _mm256_loadu_ps(b + i), acc0);
        acc1 = _mm256_fmadd_ps(_mm256_loadu_ps(a + i + 8), _mm256_loadu_ps(b + i + 8), acc1);
    }
    for (; i + 8 <= count; i += 8)
        acc0 = _mm256_fmadd_ps(_mm256_loadu_ps(a + i), _mm256_loadu_ps(b + i), acc0);
    float sum = hsum256Ps(_mm256_add_ps(acc0, acc1));
    for (; i < count; ++i)
        sum += a[i] * b[i];
    return sum;
}

/// @brief Context passed to batched RMSNorm worker slices.
struct RmsNormBatchCtx {
    float* dst; ///< Output batch pointer.
    const float* x; ///< Input batch pointer.
    const float* weight; ///< Scale vector pointer.
    std::size_t count; ///< Vector width.
    float eps; ///< Stability epsilon.
};

/// @brief Context passed to single/batched GQA attention worker slices.
struct GqaCtx {
    float* out; ///< Output buffer pointer.
    const float* q; ///< Query pointer.
    const float* kCache; ///< Key cache pointer.
    const float* vCache; ///< Value cache pointer.
    std::size_t numQHeads; ///< Query head count.
    std::size_t numKVHeads; ///< KV head count.
    std::size_t headDim; ///< Head dimension.
    std::size_t posStart; ///< Active seqLen (single) or posStart (batch).
    std::size_t batch; ///< Batch token count.
    float scale; ///< Attention scale factor.
};

/// @brief Accumulates 32 decoded AVX2 weights (`wl`, `wh`) against up to 4 batch tokens.
/// @param[in] w8 Pointer to 8 AVX2 weight vectors (`wl[0..3]`, `wh[0..3]`).
/// @param[in] scales Four floats `[d0f, m0f, d1f, m1f]`.
/// @param[out] oh Output head pointer.
/// @param[in] kvh KV head index.
/// @param[in] seqLen Active causal sequence length.
/// @throws None (noexcept).
void runGqaHeadAvx2(const GqaCtx& c, const float* qh, float* oh, std::size_t kvh, std::size_t seqLen) noexcept
{
    alignas(32) std::array<float, 512> outAcc {};
    if (c.headDim > outAcc.size()) {
        return;
    }
    const std::size_t kvDim = c.numKVHeads * c.headDim;
    std::fill_n(outAcc.data(), c.headDim, 0.0F);
    float maxScore = -std::numeric_limits<float>::infinity();
    float denom    = 0.0F;
    for (std::size_t s = 0; s < seqLen; ++s) {
        const float* ks     = c.kCache + s * kvDim + kvh * c.headDim;
        const float* vs     = c.vCache + s * kvDim + kvh * c.headDim;
        const float score   = dotF32Avx2(qh, ks, c.headDim) * c.scale;
        const float newMax  = score > maxScore ? score : maxScore;
        const float alpha   = std::exp(maxScore - newMax);
        const float w       = std::exp(score - newMax);
        denom               = denom * alpha + w;
        maxScore            = newMax;
        const __m256 alphaV = _mm256_set1_ps(alpha);
        const __m256 wV     = _mm256_set1_ps(w);
        std::size_t d       = 0;
        for (; d + 8 <= c.headDim; d += 8) {
            _mm256_store_ps(outAcc.data() + d,
                _mm256_fmadd_ps(_mm256_loadu_ps(vs + d), wV, _mm256_mul_ps(_mm256_load_ps(outAcc.data() + d), alphaV)));
        }
        for (; d < c.headDim; ++d) {
            outAcc[d] = outAcc[d] * alpha + vs[d] * w;
        }
    }
    const float inv = denom > 0.0F ? (1.0F / denom) : 0.0F;
    for (std::size_t d = 0; d < c.headDim; ++d) {
        oh[d] = outAcc[d] * inv;
    }
}

} // namespace

void matMatQ4K(x86_64::generic::ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept
{
    MatMatCtx ctx { .dst = static_cast<float*>(static_cast<void*>(args.dst.data())),
        .weights         = args.weights.data(),
        .x               = static_cast<const float*>(static_cast<const void*>(args.x.data())),
        .rows            = args.rows,
        .cols            = args.cols,
        .batch           = args.batch,
        .blocksPerRow    = args.cols / gguf::superBlockElements };
    pool.parallelFor(args.rows, minParallelRows, &matMatQ4KWorker, &ctx);
}

void matMatQ5K(x86_64::generic::ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept
{
    MatMatCtx ctx { .dst = static_cast<float*>(static_cast<void*>(args.dst.data())),
        .weights         = args.weights.data(),
        .x               = static_cast<const float*>(static_cast<const void*>(args.x.data())),
        .rows            = args.rows,
        .cols            = args.cols,
        .batch           = args.batch,
        .blocksPerRow    = args.cols / gguf::superBlockElements };
    pool.parallelFor(args.rows, minParallelRows, &matMatQ5KWorker, &ctx);
}

void matMatQ6K(x86_64::generic::ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept
{
    MatMatCtx ctx { .dst = static_cast<float*>(static_cast<void*>(args.dst.data())),
        .weights         = args.weights.data(),
        .x               = static_cast<const float*>(static_cast<const void*>(args.x.data())),
        .rows            = args.rows,
        .cols            = args.cols,
        .batch           = args.batch,
        .blocksPerRow    = args.cols / gguf::superBlockElements };
    pool.parallelFor(args.rows, minParallelRows, &matMatQ6KWorker, &ctx);
}

void matMatQ80(x86_64::generic::ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept
{
    MatMatCtx ctx { .dst = static_cast<float*>(static_cast<void*>(args.dst.data())),
        .weights         = args.weights.data(),
        .x               = static_cast<const float*>(static_cast<const void*>(args.x.data())),
        .rows            = args.rows,
        .cols            = args.cols,
        .batch           = args.batch,
        .blocksPerRow    = args.cols / gguf::q80BlockElements };
    pool.parallelFor(args.rows, minParallelRows, &matMatQ80Worker, &ctx);
}

void rmsNormBatch(x86_64::generic::ThreadPool& pool, const ::generic::RmsNormBatchArgs& args) noexcept
{
    std::vector<std::byte>& dst          = args.dst;
    const std::vector<std::byte>& x      = args.x;
    const std::vector<std::byte>& weight = args.weight;
    std::size_t count                    = args.count;
    float eps                            = args.eps;
    std::size_t batch                    = args.batch;

    RmsNormBatchCtx ctx { .dst = static_cast<float*>(static_cast<void*>(dst.data())),
        .x                     = static_cast<const float*>(static_cast<const void*>(x.data())),
        .weight                = static_cast<const float*>(static_cast<const void*>(weight.data())),
        .count                 = count,
        .eps                   = eps };
    pool.parallelFor(
        batch, 2,
        [](std::size_t begin, std::size_t end, const void* raw) noexcept {
            const RmsNormBatchCtx* c = static_cast<const RmsNormBatchCtx*>(raw);
            for (std::size_t t = begin; t < end; ++t) {
                const float* xp     = c->x + t * c->count;
                float* dp           = c->dst + t * c->count;
                const float sumSq   = dotF32Avx2(xp, xp, c->count);
                const float invRms  = 1.0F / std::sqrt(sumSq / static_cast<float>(c->count) + c->eps);
                const __m256 scaleV = _mm256_set1_ps(invRms);
                std::size_t i       = 0;
                for (; i + 8 <= c->count; i += 8)
                    _mm256_storeu_ps(dp + i,
                        _mm256_mul_ps(_mm256_mul_ps(_mm256_loadu_ps(xp + i), scaleV), _mm256_loadu_ps(c->weight + i)));
                for (; i < c->count; ++i)
                    dp[i] = xp[i] * invRms * c->weight[i];
            }
        },
        &ctx);
}

void gqaAttention(x86_64::generic::ThreadPool& pool, const ::generic::GqaArgs& args) noexcept
{
    GqaCtx ctx { .out = static_cast<float*>(static_cast<void*>(args.out.data())),
        .q            = static_cast<const float*>(static_cast<const void*>(args.q.data())),
        .kCache       = static_cast<const float*>(static_cast<const void*>(args.kCache.data())),
        .vCache       = static_cast<const float*>(static_cast<const void*>(args.vCache.data())),
        .numQHeads    = args.numQHeads,
        .numKVHeads   = args.numKVHeads,
        .headDim      = args.headDim,
        .posStart     = args.seqLen,
        .batch        = 1,
        .scale        = args.scale };
    pool.parallelFor(
        args.numQHeads, 2,
        [](std::size_t begin, std::size_t end, const void* raw) noexcept {
            const GqaCtx* c             = static_cast<const GqaCtx*>(raw);
            const std::size_t groupSize = c->numQHeads / c->numKVHeads;
            for (std::size_t h = begin; h < end; ++h) {
                runGqaHeadAvx2(*c, c->q + h * c->headDim, c->out + h * c->headDim, h / groupSize, c->posStart);
            }
        },
        &ctx);
}

void gqaAttentionBatch(x86_64::generic::ThreadPool& pool, const ::generic::GqaBatchArgs& args) noexcept
{
    GqaCtx ctx { .out = static_cast<float*>(static_cast<void*>(args.out.data())),
        .q            = static_cast<const float*>(static_cast<const void*>(args.q.data())),
        .kCache       = static_cast<const float*>(static_cast<const void*>(args.kCache.data())),
        .vCache       = static_cast<const float*>(static_cast<const void*>(args.vCache.data())),
        .numQHeads    = args.numQHeads,
        .numKVHeads   = args.numKVHeads,
        .headDim      = args.headDim,
        .posStart     = args.posStart,
        .batch        = args.batch,
        .scale        = args.scale };
    pool.parallelFor(
        args.numQHeads * args.batch, 2,
        [](std::size_t begin, std::size_t end, const void* raw) noexcept {
            const GqaCtx* c             = static_cast<const GqaCtx*>(raw);
            const std::size_t qDim      = c->numQHeads * c->headDim;
            const std::size_t groupSize = c->numQHeads / c->numKVHeads;
            for (std::size_t idx = begin; idx < end; ++idx) {
                const std::size_t t = idx / c->numQHeads;
                const std::size_t h = idx % c->numQHeads;
                runGqaHeadAvx2(*c, c->q + t * qDim + h * c->headDim, c->out + t * qDim + h * c->headDim, h / groupSize,
                    c->posStart + t + 1);
            }
        },
        &ctx);
}

float dotRowIQ4XS(const std::byte* src, const float* vec, std::size_t cols) noexcept
{
    const std::size_t blocks = cols / gguf::iq4XsBlockElements;
    float acc                = 0.0F;
    for (std::size_t b = 0; b < blocks; ++b) {
        gguf::BlockIQ4XS blk {};
        std::memcpy(&blk, src + b * gguf::iq4XsBlockBytes, sizeof(blk));
        acc += dotBlockIQ4XSAvx2(blk, vec + b * gguf::iq4XsBlockElements);
    }
    return acc;
}

#else
/// @satisfies COMP-005-12
void matMatQ4K(x86_64::generic::ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& x       = args.x;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;
    std::size_t batch                     = args.batch;
    x86_64::generic::matMatQ4K(pool, args);
}
/// @satisfies COMP-005-12
void matMatQ5K(x86_64::generic::ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& x       = args.x;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;
    std::size_t batch                     = args.batch;
    x86_64::generic::matMatQ5K(pool, args);
}
/// @satisfies COMP-005-12
void matMatQ6K(x86_64::generic::ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& x       = args.x;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;
    std::size_t batch                     = args.batch;
    x86_64::generic::matMatQ6K(pool, args);
}
/// @satisfies COMP-005-12
void matMatQ80(x86_64::generic::ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& x       = args.x;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;
    std::size_t batch                     = args.batch;
    x86_64::generic::matMatQ80(pool, args);
}

/// @satisfies COMP-005-12
void rmsNormBatch(x86_64::generic::ThreadPool& pool, const ::generic::RmsNormBatchArgs& args) noexcept
{
    std::vector<std::byte>& dst          = args.dst;
    const std::vector<std::byte>& x      = args.x;
    const std::vector<std::byte>& weight = args.weight;
    std::size_t count                    = args.count;
    float eps                            = args.eps;
    std::size_t batch                    = args.batch;
    x86_64::generic::rmsNormBatch(pool, args);
}
/// @satisfies COMP-005-12
void gqaAttention(x86_64::generic::ThreadPool& pool, const ::generic::GqaArgs& args) noexcept
{
    std::vector<std::byte>& out          = args.out;
    const std::vector<std::byte>& q      = args.q;
    const std::vector<std::byte>& kCache = args.kCache;
    const std::vector<std::byte>& vCache = args.vCache;
    std::size_t numQHeads                = args.numQHeads;
    std::size_t numKVHeads               = args.numKVHeads;
    std::size_t headDim                  = args.headDim;
    std::size_t seqLen                   = args.seqLen;
    float scale                          = args.scale;
    x86_64::generic::gqaAttention(pool, args);
}
/// @satisfies COMP-005-12
void gqaAttentionBatch(x86_64::generic::ThreadPool& pool, const ::generic::GqaBatchArgs& args) noexcept
{
    std::vector<std::byte>& out          = args.out;
    const std::vector<std::byte>& q      = args.q;
    const std::vector<std::byte>& kCache = args.kCache;
    const std::vector<std::byte>& vCache = args.vCache;
    std::size_t numQHeads                = args.numQHeads;
    std::size_t numKVHeads               = args.numKVHeads;
    std::size_t headDim                  = args.headDim;
    std::size_t posStart                 = args.posStart;
    std::size_t batch                    = args.batch;
    float scale                          = args.scale;
    x86_64::generic::gqaAttentionBatch(pool, args);
}

/// @satisfies COMP-005-12
float dotRowIQ4XS(const std::byte*, const float*, std::size_t) noexcept
{
    return 0.0F;
}

#endif

} // namespace amd::zen3
