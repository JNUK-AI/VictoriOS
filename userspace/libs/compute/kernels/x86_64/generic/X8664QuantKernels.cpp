// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / COMP-002, COMP-003, COMP-005.
#include "x86_64/generic/X8664Kernels.hpp"

#include "generic/CoreKernels.hpp"
#include "generic/QuantKernels.hpp"
#include "gguf/Quant.hpp"
#include "gguf/Types.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

#if defined(__x86_64__) || defined(_M_X64)
#include <emmintrin.h> // System V AMD64 ABI mandatory SSE2 baseline.
#define HERALD_HAVE_X86_64_SSE2 1
#else
#define HERALD_HAVE_X86_64_SSE2 0
#endif

/// @brief Quantised batched matrix multiplication kernels.
namespace x86_64::generic {

#if HERALD_HAVE_X86_64_SSE2

namespace {

/// @brief Horizontal sum of four packed single-precision lanes in an SSE2 register.
/// @param[in] v SSE2 register holding 4 floats.
/// @return Sum `v[0] + v[1] + v[2] + v[3]`.
/// @throws None (noexcept).
[[nodiscard]] inline float hsumPs(__m128 v) noexcept
{
    // misra-cpp23-exempt: MISRA-M23-001 (assume-attribute) - SSE2 _mm_shuffle_ps macro cast
    __m128 shuf = _mm_shuffle_ps(v, v, _MM_SHUFFLE(2, 3, 0, 1));
    __m128 sums = _mm_add_ps(v, shuf);
    shuf        = _mm_movehl_ps(shuf, sums);
    sums        = _mm_add_ss(sums, shuf);
    return _mm_cvtss_f32(sums);
}

/// @brief Shifts an SSE2 integer register right by 4 bytes.
/// @param[in] v Input 128-bit integer vector.
/// @return Right-shifted 128-bit integer vector.
/// @throws None (noexcept).
[[nodiscard]] inline __m128i shiftRight4Bytes(__m128i v) noexcept
{
    // misra-cpp23-exempt: MISRA-M23-001 (assume-attribute) - SSE2 _mm_srli_si128 macro cast
    return _mm_srli_si128(v, 4);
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
        sc = static_cast<std::uint8_t>(
            (scales[index + 4] & 0x0FU) | ((static_cast<unsigned int>(scales[index - 4]) >> 6U) << 4U));
        m = static_cast<std::uint8_t>((static_cast<unsigned int>(scales[index + 4]) >> 4U)
            | ((static_cast<unsigned int>(scales[index]) >> 6U) << 4U));
    }
}

/// @brief Converts 4 unsigned bytes in the low 32 bits of `x` to 4 SSE2 `float` lanes.
/// @param[in] x SSE2 register whose low 4 bytes hold unsigned integers.
/// @return Float vector `[b0, b1, b2, b3]`.
/// @throws None (noexcept).
[[nodiscard]] inline __m128 u8Low4ToF32(__m128i x) noexcept
{
    const __m128i zero = _mm_setzero_si128();
    const __m128i i16  = _mm_unpacklo_epi8(x, zero);
    const __m128i i32  = _mm_unpacklo_epi16(i16, zero);
    return _mm_cvtepi32_ps(i32);
}

/// @brief Converts 4 signed bytes in the low 32 bits of `x` to 4 SSE2 `float` lanes.
/// @param[in] x SSE2 register whose low 4 bytes hold signed integers.
/// @return Float vector `[s0, s1, s2, s3]`.
/// @throws None (noexcept).
[[nodiscard]] inline __m128 i8Low4ToF32(__m128i x) noexcept
{
    const __m128i sign8  = _mm_cmpgt_epi8(_mm_setzero_si128(), x);
    const __m128i i16    = _mm_unpacklo_epi8(x, sign8);
    const __m128i sign16 = _mm_cmpgt_epi16(_mm_setzero_si128(), i16);
    const __m128i i32    = _mm_unpacklo_epi16(i16, sign16);
    return _mm_cvtepi32_ps(i32);
}

/// @brief SSE2 dot product of two contiguous float arrays using unrolled 4-wide accumulators.
/// @brief Context passed to row-parallel F32/quantized batched matrix multiplication.
/// @brief Minimum row count to dispatch worker threads.
inline constexpr std::size_t minParallelRows = 16;

/// @brief Four-token accumulator.
using Batch4Acc = std::array<float, 4>;

struct MatMatCtx {
    float* dst; ///< Output buffer (`batch * rows`).
    const std::byte* weights; ///< Weight pointer.
    const float* x; ///< Input batch pointer (`batch * cols`).
    std::size_t rows; ///< Output row count.
    std::size_t cols; ///< Inner dimension.
    std::size_t batch; ///< Batch size.
    std::size_t blocksPerRow; ///< Blocks per row (unused for F32).
};

/// @param[in] xBase Base column offset for this sub-block pair.
/// @param[in] t0 Starting batch token index.
/// @param[out] sums Four-token `[qvLo, svLo, qvHi, svHi]` sums (16 floats).
/// @throws None (noexcept).
void accumSubBlockQ4KSse2(
    const std::uint8_t* qs, const MatMatCtx& c, std::size_t xBase, std::size_t t0, float* sums) noexcept
{
    const std::size_t tn = std::min<std::size_t>(4, c.batch - t0);
    const __m128i mask0F = _mm_set1_epi8(0x0F);
    __m128 qvLo[4] { _mm_setzero_ps(), _mm_setzero_ps(), _mm_setzero_ps(), _mm_setzero_ps() };
    __m128 svLo[4] { _mm_setzero_ps(), _mm_setzero_ps(), _mm_setzero_ps(), _mm_setzero_ps() };
    __m128 qvHi[4] { _mm_setzero_ps(), _mm_setzero_ps(), _mm_setzero_ps(), _mm_setzero_ps() };
    __m128 svHi[4] { _mm_setzero_ps(), _mm_setzero_ps(), _mm_setzero_ps(), _mm_setzero_ps() };
    for (int lane = 0; lane < 32; lane += 16) {
        const __m128i raw = _mm_loadu_si128(static_cast<const __m128i*>(static_cast<const void*>(qs + lane)));
        __m128i lo        = _mm_and_si128(raw, mask0F);
        __m128i hi        = _mm_and_si128(_mm_srli_epi16(raw, 4), mask0F);
        for (int g = 0; g < 16; g += 4) {
            const __m128 wfLo = u8Low4ToF32(lo);
            const __m128 wfHi = u8Low4ToF32(hi);
            for (std::size_t k = 0; k < tn; ++k) {
                const float* xp  = c.x + (t0 + k) * c.cols + xBase + lane + g;
                const __m128 xlo = _mm_loadu_ps(xp);
                const __m128 xhi = _mm_loadu_ps(xp + 32);
                qvLo[k]          = _mm_add_ps(qvLo[k], _mm_mul_ps(wfLo, xlo));
                svLo[k]          = _mm_add_ps(svLo[k], xlo);
                qvHi[k]          = _mm_add_ps(qvHi[k], _mm_mul_ps(wfHi, xhi));
                svHi[k]          = _mm_add_ps(svHi[k], xhi);
            }
            lo = shiftRight4Bytes(lo);
            hi = shiftRight4Bytes(hi);
        }
    }
    for (std::size_t k = 0; k < tn; ++k) {
        sums[k * 4 + 0] = hsumPs(qvLo[k]);
        sums[k * 4 + 1] = hsumPs(svLo[k]);
        sums[k * 4 + 2] = hsumPs(qvHi[k]);
        sums[k * 4 + 3] = hsumPs(svHi[k]);
    }
}

/// @brief Accumulates one Q4_K super-block across up to 4 batch tokens using SSE2.
/// @param[in] blk Decoded Q4_K super-block.
/// @param[in] c Matrix multiplication context.
/// @param[in] colOff Column offset of the block.
/// @param[in] t0 Starting batch token index.
/// @param[in,out] acc Four-token accumulator pointer.
/// @throws None (noexcept).
void accumBlockQ4KBatch4(
    const gguf::BlockQ4K& blk, const MatMatCtx& c, std::size_t colOff, std::size_t t0, Batch4Acc& acc) noexcept
{
    const std::size_t tn   = std::min<std::size_t>(4, c.batch - t0);
    const float d          = gguf::fp16ToFloat32(blk.d);
    const float dmin       = gguf::fp16ToFloat32(blk.dmin);
    const std::uint8_t* qs = blk.qs;
    for (int subBlock = 0; subBlock < 8; subBlock += 2) {
        std::uint8_t sc0 = 0;
        std::uint8_t m0  = 0;
        std::uint8_t sc1 = 0;
        std::uint8_t m1  = 0;
        unpackScaleMinK4(subBlock + 0, blk.scales, sc0, m0);
        unpackScaleMinK4(subBlock + 1, blk.scales, sc1, m1);
        std::array<float, 16> sums {};
        accumSubBlockQ4KSse2(qs, c, colOff + static_cast<std::size_t>(subBlock / 2) * 64, t0, sums.data());
        const float d0f = d * static_cast<float>(sc0);
        const float m0f = dmin * static_cast<float>(m0);
        const float d1f = d * static_cast<float>(sc1);
        const float m1f = dmin * static_cast<float>(m1);
        for (std::size_t k = 0; k < tn; ++k) {
            acc[k] += d0f * sums[k * 4 + 0] - m0f * sums[k * 4 + 1];
            acc[k] += d1f * sums[k * 4 + 2] - m1f * sums[k * 4 + 3];
        }
        qs += 32;
    }
}

/// @brief Accumulates one 64-element Q5_K sub-block pair across up to 4 tokens using SSE2.
/// @param[in] blk Decoded Q5_K super-block.
/// @param[in] subBlock Even sub-block index in `{0, 2, 4, 6}`.
/// @param[in] c Matrix multiplication context.
/// @param[in] xBase Base column offset for this sub-block pair.
/// @param[out] sums Four-token `[qvLo, svLo, qvHi, svHi]` sums (16 floats).
/// @throws None (noexcept).
void accumSubBlockQ5KSse2(
    const gguf::BlockQ5K& blk, int subBlock, const MatMatCtx& c, std::size_t xBase, float* sums) noexcept
{
    const std::size_t t0       = xBase / c.cols;
    const std::size_t colStart = xBase % c.cols;
    const std::size_t tn       = std::min<std::size_t>(4, c.batch - t0);

    const __m128i mask0F = _mm_set1_epi8(0x0F), mask1 = _mm_set1_epi8(1);
    const std::uint8_t* ql = blk.qs + (subBlock / 2) * 32;
    __m128 qvLo[4] {}, svLo[4] {}, qvHi[4] {}, svHi[4] {};
    for (std::size_t k = 0; k < 4; ++k) {
        qvLo[k] = svLo[k] = qvHi[k] = svHi[k] = _mm_setzero_ps();
    }
    for (int lane = 0; lane < 32; lane += 16) {
        const __m128i rawL = _mm_loadu_si128(static_cast<const __m128i*>(static_cast<const void*>(ql + lane)));
        const __m128i rawH = _mm_loadu_si128(static_cast<const __m128i*>(static_cast<const void*>(blk.qh + lane)));
        const __m128i hbLo = _mm_slli_epi16(_mm_and_si128(_mm_srli_epi16(rawH, subBlock), mask1), 4);
        const __m128i hbHi = _mm_slli_epi16(_mm_and_si128(_mm_srli_epi16(rawH, subBlock + 1), mask1), 4);
        __m128i lo         = _mm_or_si128(_mm_and_si128(rawL, mask0F), hbLo);
        __m128i hi         = _mm_or_si128(_mm_and_si128(_mm_srli_epi16(rawL, 4), mask0F), hbHi);
        for (int g = 0; g < 16; g += 4) {
            const __m128 wfLo = u8Low4ToF32(lo);
            const __m128 wfHi = u8Low4ToF32(hi);
            for (std::size_t k = 0; k < tn; ++k) {
                const float* xp  = c.x + (t0 + k) * c.cols + colStart + lane + g;
                const __m128 xlo = _mm_loadu_ps(xp);
                const __m128 xhi = _mm_loadu_ps(xp + 32);
                qvLo[k]          = _mm_add_ps(qvLo[k], _mm_mul_ps(wfLo, xlo));
                svLo[k]          = _mm_add_ps(svLo[k], xlo);
                qvHi[k]          = _mm_add_ps(qvHi[k], _mm_mul_ps(wfHi, xhi));
                svHi[k]          = _mm_add_ps(svHi[k], xhi);
            }
            lo = shiftRight4Bytes(lo);
            hi = shiftRight4Bytes(hi);
        }
    }
    for (std::size_t k = 0; k < tn; ++k) {
        sums[k * 4 + 0] = hsumPs(qvLo[k]);
        sums[k * 4 + 1] = hsumPs(svLo[k]);
        sums[k * 4 + 2] = hsumPs(qvHi[k]);
        sums[k * 4 + 3] = hsumPs(svHi[k]);
    }
}

/// @brief Accumulates one Q5_K super-block across up to 4 batch tokens using SSE2.
/// @param[in] blk Decoded Q5_K super-block.
/// @param[in] c Matrix multiplication context.
/// @param[in] colOff Column offset of the block.
/// @param[in] t0 Starting batch token index.
/// @param[in,out] acc Four-token accumulator pointer.
/// @throws None (noexcept).
void accumBlockQ5KBatch4(
    const gguf::BlockQ5K& blk, const MatMatCtx& c, std::size_t colOff, std::size_t t0, Batch4Acc& acc) noexcept
{
    const std::size_t tn = std::min<std::size_t>(4, c.batch - t0);
    const float d        = gguf::fp16ToFloat32(blk.d);
    const float dmin     = gguf::fp16ToFloat32(blk.dmin);
    for (int subBlock = 0; subBlock < 8; subBlock += 2) {
        std::uint8_t sc0 = 0;
        std::uint8_t m0  = 0;
        std::uint8_t sc1 = 0;
        std::uint8_t m1  = 0;
        unpackScaleMinK4(subBlock + 0, blk.scales, sc0, m0);
        unpackScaleMinK4(subBlock + 1, blk.scales, sc1, m1);
        std::array<float, 16> sums {};
        const std::size_t colStart = colOff + static_cast<std::size_t>(subBlock / 2) * 64;
        accumSubBlockQ5KSse2(blk, subBlock, c, t0 * c.cols + colStart, sums.data());
        const float d0f = d * static_cast<float>(sc0);
        const float m0f = dmin * static_cast<float>(m0);
        const float d1f = d * static_cast<float>(sc1);
        const float m1f = dmin * static_cast<float>(m1);
        for (std::size_t k = 0; k < tn; ++k) {
            acc[k] += d0f * sums[k * 4 + 0] - m0f * sums[k * 4 + 1];
            acc[k] += d1f * sums[k * 4 + 2] - m1f * sums[k * 4 + 3];
        }
    }
}

/// @brief Accumulates four unpacked 16-byte Q6_K chunks against up to 4 tokens using SSE2.
/// @param[in] q4 Four SSE2 registers holding 16-byte unsigned 6-bit weights.
/// @param[in] scales Four scaled float factors `[s0, s2, s4, s6]`.
/// @param[in] c Matrix multiplication context.
/// @param[in] xBase Encoded `t0 * c.cols + colOff + half * 128 + l` offset.
/// @param[in,out] acc Four-token accumulator pointer.
/// @throws None (noexcept).
void accumQ6KQuadSse2(
    const __m128i* q4, const float* scales, const MatMatCtx& c, std::size_t xBase, Batch4Acc& acc) noexcept
{
    const std::size_t t0       = xBase / c.cols;
    const std::size_t colStart = xBase % c.cols;
    const std::size_t tn       = std::min<std::size_t>(4, c.batch - t0);
    const __m128 thirtyTwo     = _mm_set1_ps(32.0F);
    __m128i q1                 = q4[0];
    __m128i q2                 = q4[1];
    __m128i q3                 = q4[2];
    __m128i q4v                = q4[3];
    __m128 a1[4] {}, a2[4] {}, a3[4] {}, a4[4] {};
    for (std::size_t k = 0; k < 4; ++k) {
        a1[k] = a2[k] = a3[k] = a4[k] = _mm_setzero_ps();
    }
    for (std::size_t g = 0; g < 16; g += 4) {
        const __m128 w1 = _mm_sub_ps(u8Low4ToF32(q1), thirtyTwo);
        const __m128 w2 = _mm_sub_ps(u8Low4ToF32(q2), thirtyTwo);
        const __m128 w3 = _mm_sub_ps(u8Low4ToF32(q3), thirtyTwo);
        const __m128 w4 = _mm_sub_ps(u8Low4ToF32(q4v), thirtyTwo);
        for (std::size_t k = 0; k < tn; ++k) {
            const float* xp = c.x + (t0 + k) * c.cols + colStart + g;
            a1[k]           = _mm_add_ps(a1[k], _mm_mul_ps(w1, _mm_loadu_ps(xp + 0)));
            a2[k]           = _mm_add_ps(a2[k], _mm_mul_ps(w2, _mm_loadu_ps(xp + 32)));
            a3[k]           = _mm_add_ps(a3[k], _mm_mul_ps(w3, _mm_loadu_ps(xp + 64)));
            a4[k]           = _mm_add_ps(a4[k], _mm_mul_ps(w4, _mm_loadu_ps(xp + 96)));
        }
        q1  = shiftRight4Bytes(q1);
        q2  = shiftRight4Bytes(q2);
        q3  = shiftRight4Bytes(q3);
        q4v = shiftRight4Bytes(q4v);
    }
    for (std::size_t k = 0; k < tn; ++k) {
        acc[k] += scales[0] * hsumPs(a1[k]) + scales[1] * hsumPs(a2[k]) + scales[2] * hsumPs(a3[k])
            + scales[3] * hsumPs(a4[k]);
    }
}

/// @brief Accumulates one 128-element Q6_K half-block across up to 4 tokens using SSE2.
/// @param[in] blk Decoded Q6_K super-block.
/// @param[in] half Half index (`0` or `1`).
/// @param[in] c Matrix multiplication context.
/// @param[in] xBase Encoded `t0 * c.cols + colOff` offset.
/// @param[in,out] acc Four-token accumulator pointer.
/// @throws None (noexcept).
void accumHalfQ6KSse2(
    const gguf::BlockQ6K& blk, std::size_t half, const MatMatCtx& c, std::size_t xBase, Batch4Acc& acc) noexcept
{
    const __m128i mask0F = _mm_set1_epi8(0x0F), mask03 = _mm_set1_epi8(0x03);

    const float d          = gguf::fp16ToFloat32(blk.d);
    const std::uint8_t* ql = blk.ql + half * 64;
    const std::uint8_t* qh = blk.qh + half * 32;
    const std::int8_t* sc  = blk.scales + half * 8;
    for (std::size_t lane = 0; lane < 32; lane += 16) {
        const std::size_t is = lane / 16;
        const __m128i rawL0  = _mm_loadu_si128(static_cast<const __m128i*>(static_cast<const void*>(ql + lane)));
        const __m128i rawL1  = _mm_loadu_si128(static_cast<const __m128i*>(static_cast<const void*>(ql + lane + 32)));
        const __m128i rawH   = _mm_loadu_si128(static_cast<const __m128i*>(static_cast<const void*>(qh + lane)));
        const __m128i q4[4] {
            _mm_or_si128(_mm_and_si128(rawL0, mask0F), _mm_slli_epi16(_mm_and_si128(rawH, mask03), 4)),
            _mm_or_si128(
                _mm_and_si128(rawL1, mask0F), _mm_slli_epi16(_mm_and_si128(_mm_srli_epi16(rawH, 2), mask03), 4)),
            _mm_or_si128(_mm_and_si128(_mm_srli_epi16(rawL0, 4), mask0F),
                _mm_slli_epi16(_mm_and_si128(_mm_srli_epi16(rawH, 4), mask03), 4)),
            _mm_or_si128(_mm_and_si128(_mm_srli_epi16(rawL1, 4), mask0F),
                _mm_slli_epi16(_mm_and_si128(_mm_srli_epi16(rawH, 6), mask03), 4)),
        };
        const float scales[4] { d * static_cast<float>(sc[is + 0]), d * static_cast<float>(sc[is + 2]),
            d * static_cast<float>(sc[is + 4]), d * static_cast<float>(sc[is + 6]) };
        accumQ6KQuadSse2(q4, scales, c, xBase + half * 128 + lane, acc);
    }
}

/// @brief Accumulates one Q6_K super-block across up to 4 batch tokens using SSE2.
/// @param[in] blk Decoded Q6_K super-block.
/// @param[in] c Matrix multiplication context.
/// @param[in] colOff Column offset of the super-block.
/// @param[in] t0 Starting batch token index.
/// @param[in,out] acc Four-token accumulator pointer.
/// @throws None (noexcept).
void accumBlockQ6KBatch4(
    const gguf::BlockQ6K& blk, const MatMatCtx& c, std::size_t colOff, std::size_t t0, Batch4Acc& acc) noexcept
{
    accumHalfQ6KSse2(blk, 0, c, t0 * c.cols + colOff, acc);
    accumHalfQ6KSse2(blk, 1, c, t0 * c.cols + colOff, acc);
}

/// @brief Accumulates one Q8_0 block across up to 4 batch tokens using SSE2.
/// @param[in] blk Decoded Q8_0 block.
/// @param[in] c Matrix multiplication context.
/// @param[in] colOff Column offset of the block.
/// @param[in] t0 Starting batch token index.
/// @param[in,out] acc Four-token accumulator pointer.
/// @throws None (noexcept).
void accumBlockQ80Batch4(
    const gguf::BlockQ80& blk, const MatMatCtx& c, std::size_t colOff, std::size_t t0, Batch4Acc& acc) noexcept
{
    const std::size_t tn = std::min<std::size_t>(4, c.batch - t0);
    const float d        = gguf::fp16ToFloat32(blk.d);
    __m128 bv[4] { _mm_setzero_ps(), _mm_setzero_ps(), _mm_setzero_ps(), _mm_setzero_ps() };
    for (int lane = 0; lane < 32; lane += 16) {
        __m128i q = _mm_loadu_si128(static_cast<const __m128i*>(static_cast<const void*>(blk.qs + lane)));
        for (int g = 0; g < 16; g += 4) {
            const __m128 wf = i8Low4ToF32(q);
            for (std::size_t k = 0; k < tn; ++k) {
                bv[k] = _mm_add_ps(bv[k], _mm_mul_ps(wf, _mm_loadu_ps(c.x + (t0 + k) * c.cols + colOff + lane + g)));
            }
            q = shiftRight4Bytes(q);
        }
    }
    for (std::size_t k = 0; k < tn; ++k) {
        acc[k] += d * hsumPs(bv[k]);
    }
}

/// @brief Worker callback for batched Q4_K matrix multiplication.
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
                accumBlockQ4KBatch4(blk, *c, b * gguf::superBlockElements, t0, acc);
            }
            for (std::size_t k = 0; k < tn; ++k) {
                c->dst[(t0 + k) * c->rows + r] = acc[k];
            }
        }
    }
}

/// @brief Worker callback for batched Q5_K matrix multiplication.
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
                accumBlockQ5KBatch4(blk, *c, b * gguf::superBlockElements, t0, acc);
            }
            for (std::size_t k = 0; k < tn; ++k) {
                c->dst[(t0 + k) * c->rows + r] = acc[k];
            }
        }
    }
}

/// @brief Worker callback for batched Q6_K matrix multiplication.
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
                accumBlockQ6KBatch4(blk, *c, b * gguf::superBlockElements, t0, acc);
            }
            for (std::size_t k = 0; k < tn; ++k) {
                c->dst[(t0 + k) * c->rows + r] = acc[k];
            }
        }
    }
}

/// @brief Worker callback for batched Q8_0 matrix multiplication.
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
                accumBlockQ80Batch4(blk, *c, b * gguf::q80BlockElements, t0, acc);
            }
            for (std::size_t k = 0; k < tn; ++k) {
                c->dst[(t0 + k) * c->rows + r] = acc[k];
            }
        }
    }
}

/// @brief Runs online-softmax SSE2 causal GQA for a single query head.
/// @param[in] c GQA dispatch context.
/// @param[in] qh Query head pointer.

/// @param[in] a First float pointer.
/// @param[in] b Second float pointer.
/// @param[in] count Element count.
/// @return Inner product `sum(a[i] * b[i])`.
/// @throws None (noexcept).
[[nodiscard]] inline float dotF32Sse2(const float* a, const float* b, std::size_t count) noexcept
{
    __m128 acc0   = _mm_setzero_ps();
    __m128 acc1   = _mm_setzero_ps();
    std::size_t i = 0;
    for (; i + 8 <= count; i += 8) {
        acc0 = _mm_add_ps(acc0, _mm_mul_ps(_mm_loadu_ps(a + i), _mm_loadu_ps(b + i)));
        acc1 = _mm_add_ps(acc1, _mm_mul_ps(_mm_loadu_ps(a + i + 4), _mm_loadu_ps(b + i + 4)));
    }
    for (; i + 4 <= count; i += 4)
        acc0 = _mm_add_ps(acc0, _mm_mul_ps(_mm_loadu_ps(a + i), _mm_loadu_ps(b + i)));
    float sum = hsumPs(_mm_add_ps(acc0, acc1));
    for (; i < count; ++i)
        sum += a[i] * b[i];
    return sum;
}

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

/// @brief Four-token accumulator type alias avoiding template commas in parameter lists.
using Batch4Acc = std::array<float, 4>;

/// @brief Accumulates one 64-element Q4_K sub-block pair across up to 4 tokens using SSE2.
/// @param[in] qs Pointer to 32 nibble bytes.
/// @param[in] c Matrix multiplication context.
/// @param[out] oh Output head pointer.
/// @param[in] kvh KV head index.
/// @param[in] seqLen Active causal sequence length.
/// @throws None (noexcept).
void runGqaHeadSse2(const GqaCtx& c, const float* qh, float* oh, std::size_t kvh, std::size_t seqLen) noexcept
{
    std::array<float, 512> outAcc {};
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
        const float score   = dotF32Sse2(qh, ks, c.headDim) * c.scale;
        const float newMax  = score > maxScore ? score : maxScore;
        const float alpha   = std::exp(maxScore - newMax);
        const float w       = std::exp(score - newMax);
        denom               = denom * alpha + w;
        maxScore            = newMax;
        const __m128 alphaV = _mm_set1_ps(alpha);
        const __m128 wV     = _mm_set1_ps(w);
        std::size_t d       = 0;
        for (; d + 4 <= c.headDim; d += 4) {
            _mm_storeu_ps(outAcc.data() + d,
                _mm_add_ps(_mm_mul_ps(_mm_loadu_ps(outAcc.data() + d), alphaV), _mm_mul_ps(_mm_loadu_ps(vs + d), wV)));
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

void matMatQ4K(ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept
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

void matMatQ5K(ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept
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

void matMatQ6K(ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept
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

void matMatQ80(ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept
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

void gqaAttention(ThreadPool& pool, const ::generic::GqaArgs& args) noexcept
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
                runGqaHeadSse2(*c, c->q + h * c->headDim, c->out + h * c->headDim, h / groupSize, c->posStart);
            }
        },
        &ctx);
}

void gqaAttentionBatch(ThreadPool& pool, const ::generic::GqaBatchArgs& args) noexcept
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
                runGqaHeadSse2(*c, c->q + t * qDim + h * c->headDim, c->out + t * qDim + h * c->headDim, h / groupSize,
                    c->posStart + t + 1);
            }
        },
        &ctx);
}

#else

/// @satisfies COMP-005-11
void matMatQ4K(ThreadPool&, const ::generic::MatMatArgs& args) noexcept
{
    ::generic::matMatQ4K(args);
}
/// @satisfies COMP-005-11
void matMatQ5K(ThreadPool&, const ::generic::MatMatArgs& args) noexcept
{
    ::generic::matMatQ5K(args);
}
/// @satisfies COMP-005-11
void matMatQ6K(ThreadPool&, const ::generic::MatMatArgs& args) noexcept
{
    ::generic::matMatQ6K(args);
}
/// @satisfies COMP-005-11
void matMatQ80(ThreadPool&, const ::generic::MatMatArgs& args) noexcept
{
    ::generic::matMatQ80(args);
}

/// @satisfies COMP-005-11
void gqaAttention(ThreadPool&, const ::generic::GqaArgs& args) noexcept
{
    ::generic::gqaAttention(args);
}
/// @satisfies COMP-005-11
void gqaAttentionBatch(ThreadPool&, const ::generic::GqaBatchArgs& args) noexcept
{
    ::generic::gqaAttentionBatch(args);
}

#endif

} // namespace x86_64::generic
