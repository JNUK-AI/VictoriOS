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

namespace x86_64::generic {

/// @satisfies COMP-005-02
bool isAvailable() noexcept
{
#if HERALD_HAVE_X86_64_SSE2
    return true;
#else
    return false;
#endif
}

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

/// @brief Accumulates a fused `Q4_K` super-block dot product directly into 1 token accumulator (`COMP-002`,
/// `COMP-005`).
/// @param[in] blk `Q4_K` super-block (144 bytes).
/// @param[in] v Input FP32 activation slice of 256 floats.
/// @return Block dot-product contribution.
/// @throws None (noexcept).
[[nodiscard]] inline float dotBlockQ4KSse2(const gguf::BlockQ4K& blk, const float* v) noexcept
{
    const float d          = gguf::fp16ToFloat32(blk.d);
    const float dmin       = gguf::fp16ToFloat32(blk.dmin);
    const __m128i mask0F   = _mm_set1_epi8(0x0F);
    float acc              = 0.0F;
    int subBlock           = 0;
    const std::uint8_t* qs = blk.qs;

    for (int j = 0; j < 256; j += 64) {
        std::uint8_t sc0 = 0;
        std::uint8_t m0  = 0;
        std::uint8_t sc1 = 0;
        std::uint8_t m1  = 0;
        unpackScaleMinK4(subBlock + 0, blk.scales, sc0, m0);
        unpackScaleMinK4(subBlock + 1, blk.scales, sc1, m1);

        __m128 qvLo      = _mm_setzero_ps();
        __m128 svLo      = _mm_setzero_ps();
        __m128 qvHi      = _mm_setzero_ps();
        __m128 svHi      = _mm_setzero_ps();
        const float* vlo = v + j;
        const float* vhi = v + j + 32;

        for (int lane = 0; lane < 32; lane += 16) {
            const __m128i raw = _mm_loadu_si128(static_cast<const __m128i*>(static_cast<const void*>(qs + lane)));
            __m128i lo        = _mm_and_si128(raw, mask0F);
            __m128i hi        = _mm_and_si128(_mm_srli_epi16(raw, 4), mask0F);

            for (int g = 0; g < 16; g += 4) {
                const __m128 xlo = _mm_loadu_ps(vlo + lane + g);
                const __m128 xhi = _mm_loadu_ps(vhi + lane + g);
                qvLo             = _mm_add_ps(qvLo, _mm_mul_ps(u8Low4ToF32(lo), xlo));
                svLo             = _mm_add_ps(svLo, xlo);
                qvHi             = _mm_add_ps(qvHi, _mm_mul_ps(u8Low4ToF32(hi), xhi));
                svHi             = _mm_add_ps(svHi, xhi);
                lo               = shiftRight4Bytes(lo);
                hi               = shiftRight4Bytes(hi);
            }
        }
        acc += (d * static_cast<float>(sc0)) * hsumPs(qvLo) - (dmin * static_cast<float>(m0)) * hsumPs(svLo);
        acc += (d * static_cast<float>(sc1)) * hsumPs(qvHi) - (dmin * static_cast<float>(m1)) * hsumPs(svHi);
        qs += 32;
        subBlock += 2;
    }
    return acc;
}

/// @brief Accumulates 16 unsigned byte weights against 16 FP32 activations using SSE2.
/// @param[in] lo 128-bit vector holding 16 unsigned bytes.
/// @param[in] v Pointer to 16 contiguous FP32 activations.
/// @param[in,out] qv Weighted accumulator.
/// @param[in,out] sv Unweighted activation sum accumulator.
/// @throws None (noexcept).
[[gnu::always_inline]] inline void accumU8x16Sse2(__m128i lo, const float* v, __m128& qv, __m128& sv) noexcept
{
    for (int g = 0; g < 16; g += 4) {
        const __m128 x = _mm_loadu_ps(v + g);
        qv             = _mm_add_ps(qv, _mm_mul_ps(u8Low4ToF32(lo), x));
        sv             = _mm_add_ps(sv, x);
        lo             = shiftRight4Bytes(lo);
    }
}

/// @brief Computes one 16-element centred `Q6_K` SSE2 dot product.
/// @param[in] q 128-bit vector holding 16 unsigned 6-bit weights.
/// @param[in] v Pointer to 16 contiguous FP32 activations.
/// @return Centred dot product `sum((q[i] - 32) * v[i])`.
/// @throws None (noexcept).
[[nodiscard, gnu::always_inline]] inline float dotQ6K16Sse2(__m128i q, const float* v) noexcept
{
    const __m128 thirtyTwo = _mm_set1_ps(32.0F);
    __m128 acc             = _mm_setzero_ps();
    for (std::size_t g = 0; g < 16; g += 4) {
        acc = _mm_add_ps(acc, _mm_mul_ps(_mm_sub_ps(u8Low4ToF32(q), thirtyTwo), _mm_loadu_ps(v + g)));
        q   = shiftRight4Bytes(q);
    }
    return hsumPs(acc);
}

/// @brief Accumulates a fused `Q5_K` super-block dot product directly into a float (`COMP-002`, `COMP-005`).
/// @param[in] blk `Q5_K` super-block (176 bytes).
/// @param[in] v Input FP32 activation slice of 256 floats.
/// @return Block dot-product contribution.
/// @throws None (noexcept).
[[nodiscard]] inline float dotBlockQ5KSse2(const gguf::BlockQ5K& blk, const float* v) noexcept
{
    const float d          = gguf::fp16ToFloat32(blk.d);
    const float dmin       = gguf::fp16ToFloat32(blk.dmin);
    const __m128i mask0F   = _mm_set1_epi8(0x0F);
    const __m128i mask1    = _mm_set1_epi8(1);
    float acc              = 0.0F;
    int subBlock           = 0;
    const std::uint8_t* ql = blk.qs;
    for (int j = 0; j < 256; j += 64) {
        std::uint8_t sc0 = 0;
        std::uint8_t m0  = 0;
        std::uint8_t sc1 = 0;
        std::uint8_t m1  = 0;
        unpackScaleMinK4(subBlock + 0, blk.scales, sc0, m0);
        unpackScaleMinK4(subBlock + 1, blk.scales, sc1, m1);
        __m128 qvLo = _mm_setzero_ps();
        __m128 svLo = _mm_setzero_ps();
        __m128 qvHi = _mm_setzero_ps();
        __m128 svHi = _mm_setzero_ps();
        for (int lane = 0; lane < 32; lane += 16) {
            const __m128i rawL = _mm_loadu_si128(static_cast<const __m128i*>(static_cast<const void*>(ql + lane)));
            const __m128i rawH = _mm_loadu_si128(static_cast<const __m128i*>(static_cast<const void*>(blk.qh + lane)));
            const __m128i hbLo = _mm_slli_epi16(_mm_and_si128(_mm_srli_epi16(rawH, subBlock), mask1), 4);
            const __m128i hbHi = _mm_slli_epi16(_mm_and_si128(_mm_srli_epi16(rawH, subBlock + 1), mask1), 4);
            accumU8x16Sse2(_mm_or_si128(_mm_and_si128(rawL, mask0F), hbLo), v + j + lane, qvLo, svLo);
            accumU8x16Sse2(
                _mm_or_si128(_mm_and_si128(_mm_srli_epi16(rawL, 4), mask0F), hbHi), v + j + 32 + lane, qvHi, svHi);
        }
        acc += (d * static_cast<float>(sc0)) * hsumPs(qvLo) - (dmin * static_cast<float>(m0)) * hsumPs(svLo);
        acc += (d * static_cast<float>(sc1)) * hsumPs(qvHi) - (dmin * static_cast<float>(m1)) * hsumPs(svHi);
        ql += 32;
        subBlock += 2;
    }
    return acc;
}

/// @brief Accumulates a fused `Q6_K` super-block dot product directly into a float (`COMP-002`, `COMP-005`).
/// @param[in] blk `Q6_K` super-block (210 bytes).
/// @param[in] v Input FP32 activation slice of 256 floats.
/// @return Block dot-product contribution.
/// @throws None (noexcept).
[[nodiscard]] inline float dotBlockQ6KSse2(const gguf::BlockQ6K& blk, const float* v) noexcept
{
    const float d          = gguf::fp16ToFloat32(blk.d);
    const __m128i mask0F   = _mm_set1_epi8(0x0F);
    const __m128i mask03   = _mm_set1_epi8(0x03);
    const std::uint8_t* ql = blk.ql;
    const std::uint8_t* qh = blk.qh;
    const std::int8_t* sc  = blk.scales;
    float acc              = 0.0F;
    for (std::size_t n = 0; n < 256; n += 128) {
        for (std::size_t lane = 0; lane < 32; lane += 16) {
            const std::size_t is = lane / 16;
            const __m128i rawL0  = _mm_loadu_si128(static_cast<const __m128i*>(static_cast<const void*>(ql + lane)));
            const __m128i rawL1
                = _mm_loadu_si128(static_cast<const __m128i*>(static_cast<const void*>(ql + lane + 32)));
            const __m128i rawH = _mm_loadu_si128(static_cast<const __m128i*>(static_cast<const void*>(qh + lane)));
            const __m128i q1
                = _mm_or_si128(_mm_and_si128(rawL0, mask0F), _mm_slli_epi16(_mm_and_si128(rawH, mask03), 4));
            const __m128i q2 = _mm_or_si128(
                _mm_and_si128(rawL1, mask0F), _mm_slli_epi16(_mm_and_si128(_mm_srli_epi16(rawH, 2), mask03), 4));
            const __m128i q3 = _mm_or_si128(_mm_and_si128(_mm_srli_epi16(rawL0, 4), mask0F),
                _mm_slli_epi16(_mm_and_si128(_mm_srli_epi16(rawH, 4), mask03), 4));
            const __m128i q4 = _mm_or_si128(_mm_and_si128(_mm_srli_epi16(rawL1, 4), mask0F),
                _mm_slli_epi16(_mm_and_si128(_mm_srli_epi16(rawH, 6), mask03), 4));
            acc += (d * static_cast<float>(sc[is + 0])) * dotQ6K16Sse2(q1, v + n + lane + 0);
            acc += (d * static_cast<float>(sc[is + 2])) * dotQ6K16Sse2(q2, v + n + lane + 32);
            acc += (d * static_cast<float>(sc[is + 4])) * dotQ6K16Sse2(q3, v + n + lane + 64);
            acc += (d * static_cast<float>(sc[is + 6])) * dotQ6K16Sse2(q4, v + n + lane + 96);
        }
        ql += 64;
        qh += 32;
        sc += 8;
    }
    return acc;
}

/// @brief Accumulates a fused `Q8_0` 32-element block dot product directly into a float (`COMP-002`, `COMP-005`).
/// @param[in] blk `Q8_0` block (34 bytes).
/// @param[in] v Input FP32 activation slice of 32 floats.
/// @return Block dot-product contribution.
/// @throws None (noexcept).
[[nodiscard]] inline float dotBlockQ80Sse2(const gguf::BlockQ80& blk, const float* v) noexcept
{
    const float d = gguf::fp16ToFloat32(blk.d);
    __m128 acc0   = _mm_setzero_ps();
    __m128 acc1   = _mm_setzero_ps();
    for (int lane = 0; lane < 32; lane += 16) {
        __m128i q = _mm_loadu_si128(static_cast<const __m128i*>(static_cast<const void*>(blk.qs + lane)));
        for (int g = 0; g < 16; g += 4) {
            const __m128 wf = i8Low4ToF32(q);
            const __m128 vf = _mm_loadu_ps(v + lane + g);
            if (g < 8)
                acc0 = _mm_add_ps(acc0, _mm_mul_ps(wf, vf));
            else
                acc1 = _mm_add_ps(acc1, _mm_mul_ps(wf, vf));
            q = shiftRight4Bytes(q);
        }
    }
    return d * hsumPs(_mm_add_ps(acc0, acc1));
}

/// @brief Minimum row count threshold for waking worker threads on matrix ops.
inline constexpr std::size_t minParallelRows = 16;

/// @brief Context passed to row-parallel F32 matrix-vector worker slices.
struct MatVecF32Ctx {
    float* dst; ///< Output float pointer.
    const float* weights; ///< Row-major F32 weight pointer.
    const float* vec; ///< Input activation pointer.
    std::size_t cols; ///< Inner dimension.
};

/// @brief Context passed to row-parallel quantized matrix-vector worker slices.
struct MatVecQuantCtx {
    float* dst; ///< Output float pointer.
    const std::byte* weights; ///< Row-major quantized weight pointer.
    const float* vec; ///< Input activation pointer.
    std::size_t cols; ///< Inner dimension.
    std::size_t blocksPerRow; ///< Quantized blocks per row.
};

/// @brief Context passed to row-parallel fused Q4_K SwiGLU.
struct FusedSwiGluCtx {
    float* dst; ///< Output pointer.
    const std::byte* gateWeights; ///< Gate Q4_K weights.
    const std::byte* upWeights; ///< Up Q4_K weights.
    const float* vec; ///< Input vector.
    std::size_t cols; ///< Inner dimension.
    std::size_t blocksPerRow; ///< Super-blocks per row.
};

/// @brief Context passed to batched RMSNorm worker slices.
struct RmsNormBatchCtx {
    float* dst; ///< Output batch pointer.
    const float* x; ///< Input batch pointer.
    const float* weight; ///< Scale vector pointer.
    std::size_t count; ///< Vector width.
    float eps; ///< Stability epsilon.
};
/// @brief Context passed to parallel argmax reduction.
struct ArgmaxCtx {
    const float* logits; ///< Input logits pointer.
    std::size_t count; ///< Total logits count.
    float* localMax; ///< Per-chunk maximum value output.
    std::uint32_t* localIdx; ///< Per-chunk winning index output.
    std::size_t chunkCount { 1 }; ///< Number of chunks.
};
/// @brief Worker callback finding per-chunk argmax over `[begin, end)`.
/// @param[in] begin First chunk index.
/// @param[in] end One-past-last chunk index.
/// @param[in] raw Opaque pointer to `ArgmaxCtx`.
/// @throws None (noexcept).
void argmaxWorker(std::size_t begin, std::size_t end, const void* raw) noexcept
{
    const ArgmaxCtx* c         = static_cast<const ArgmaxCtx*>(raw);
    const std::size_t perChunk = (c->count / c->chunkCount) + (((c->count % c->chunkCount) != 0U) ? 1U : 0U);
    for (std::size_t ch = begin; ch < end; ++ch) {
        const std::size_t lo = std::min(c->count, ch * perChunk);
        const std::size_t hi = std::min(c->count, lo + perChunk);
        if (lo >= hi) {
            c->localMax[ch] = -std::numeric_limits<float>::infinity();
            c->localIdx[ch] = static_cast<std::uint32_t>(c->count);
            continue;
        }
        float bestVal         = c->logits[lo];
        std::uint32_t bestIdx = static_cast<std::uint32_t>(lo);
        for (std::size_t i = lo + 1; i < hi; ++i) {
            const float v = c->logits[i];
            if (v > bestVal) {
                bestVal = v;
                bestIdx = static_cast<std::uint32_t>(i);
            }
        }
        c->localMax[ch] = bestVal;
        c->localIdx[ch] = bestIdx;
    }
}

/// @brief Context passed to row-parallel F32/quantized batched matrix multiplication.
struct MatMatCtx {
    float* dst; ///< Output buffer (`batch * rows`).
    const std::byte* weights; ///< Weight pointer.
    const float* x; ///< Input batch pointer (`batch * cols`).
    std::size_t rows; ///< Output row count.
    std::size_t cols; ///< Inner dimension.
    std::size_t batch; ///< Batch size.
    std::size_t blocksPerRow; ///< Blocks per row (unused for F32).
};

/// @brief Computes fused dot product for one Q4_K row using SSE2.
/// @param[in] rowPtr Pointer to row's Q4_K super-blocks.
/// @param[in] vec Input activation pointer.
/// @param[in] blocksPerRow Super-blocks per row.
/// @return Dot product value.
/// @throws None (noexcept).
[[nodiscard]] float dotRowQ4K(const std::byte* rowPtr, const float* vec, std::size_t blocksPerRow) noexcept
{
    float acc = 0.0F;
    for (std::size_t b = 0; b < blocksPerRow; ++b) {
        gguf::BlockQ4K blk {};
        std::memcpy(&blk, rowPtr + b * gguf::q4KBlockBytes, sizeof(blk));
        acc += dotBlockQ4KSse2(blk, vec + b * gguf::superBlockElements);
    }
    return acc;
}

/// @brief Computes fused dot product for one Q5_K row using SSE2.
/// @param[in] rowPtr Pointer to row's Q5_K super-blocks.
/// @param[in] vec Input activation pointer.
/// @param[in] blocksPerRow Super-blocks per row.
/// @return Dot product value.
/// @throws None (noexcept).
[[nodiscard]] float dotRowQ5K(const std::byte* rowPtr, const float* vec, std::size_t blocksPerRow) noexcept
{
    float acc = 0.0F;
    for (std::size_t b = 0; b < blocksPerRow; ++b) {
        gguf::BlockQ5K blk {};
        std::memcpy(&blk, rowPtr + b * gguf::q5KBlockBytes, sizeof(blk));
        acc += dotBlockQ5KSse2(blk, vec + b * gguf::superBlockElements);
    }
    return acc;
}

/// @brief Computes fused dot product for one Q6_K row using SSE2.
/// @param[in] rowPtr Pointer to row's Q6_K super-blocks.
/// @param[in] vec Input activation pointer.
/// @param[in] blocksPerRow Super-blocks per row.
/// @return Dot product value.
/// @throws None (noexcept).
[[nodiscard]] float dotRowQ6K(const std::byte* rowPtr, const float* vec, std::size_t blocksPerRow) noexcept
{
    float acc = 0.0F;
    for (std::size_t b = 0; b < blocksPerRow; ++b) {
        gguf::BlockQ6K blk {};
        std::memcpy(&blk, rowPtr + b * gguf::q6KBlockBytes, sizeof(blk));
        acc += dotBlockQ6KSse2(blk, vec + b * gguf::superBlockElements);
    }
    return acc;
}

/// @brief Computes fused dot product for one Q8_0 row using SSE2.
/// @param[in] rowPtr Pointer to row's Q8_0 blocks.
/// @param[in] vec Input activation pointer.
/// @param[in] blocksPerRow Blocks per row.
/// @return Dot product value.
/// @throws None (noexcept).
[[nodiscard]] float dotRowQ80(const std::byte* rowPtr, const float* vec, std::size_t blocksPerRow) noexcept
{
    float acc = 0.0F;
    for (std::size_t b = 0; b < blocksPerRow; ++b) {
        gguf::BlockQ80 blk {};
        std::memcpy(&blk, rowPtr + b * gguf::q80BlockBytes, sizeof(blk));
        acc += dotBlockQ80Sse2(blk, vec + b * gguf::q80BlockElements);
    }
    return acc;
}

} // namespace

void matVecF32(ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& vec     = args.vec;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;

    MatVecF32Ctx ctx { .dst = static_cast<float*>(static_cast<void*>(dst.data())),
        .weights            = static_cast<const float*>(static_cast<const void*>(weights.data())),
        .vec                = static_cast<const float*>(static_cast<const void*>(vec.data())),
        .cols               = cols };
    pool.parallelFor(
        rows, minParallelRows,
        [](std::size_t begin, std::size_t end, const void* raw) noexcept {
            const MatVecF32Ctx* c = static_cast<const MatVecF32Ctx*>(raw);
            for (std::size_t r = begin; r < end; ++r)
                c->dst[r] = dotF32Sse2(c->weights + r * c->cols, c->vec, c->cols);
        },
        &ctx);
}

void matVecQ4K(ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& vec     = args.vec;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;

    MatVecQuantCtx ctx { .dst = static_cast<float*>(static_cast<void*>(dst.data())),
        .weights              = weights.data(),
        .vec                  = static_cast<const float*>(static_cast<const void*>(vec.data())),
        .cols                 = cols,
        .blocksPerRow         = cols / gguf::superBlockElements };
    pool.parallelFor(
        rows, minParallelRows,
        [](std::size_t begin, std::size_t end, const void* raw) noexcept {
            const MatVecQuantCtx* c    = static_cast<const MatVecQuantCtx*>(raw);
            const std::size_t rowBytes = c->blocksPerRow * gguf::q4KBlockBytes;
            for (std::size_t r = begin; r < end; ++r)
                c->dst[r] = dotRowQ4K(c->weights + r * rowBytes, c->vec, c->blocksPerRow);
        },
        &ctx);
}

void matVecQ5K(ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& vec     = args.vec;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;

    MatVecQuantCtx ctx { .dst = static_cast<float*>(static_cast<void*>(dst.data())),
        .weights              = weights.data(),
        .vec                  = static_cast<const float*>(static_cast<const void*>(vec.data())),
        .cols                 = cols,
        .blocksPerRow         = cols / gguf::superBlockElements };
    pool.parallelFor(
        rows, minParallelRows,
        [](std::size_t begin, std::size_t end, const void* raw) noexcept {
            const MatVecQuantCtx* c    = static_cast<const MatVecQuantCtx*>(raw);
            const std::size_t rowBytes = c->blocksPerRow * gguf::q5KBlockBytes;
            for (std::size_t r = begin; r < end; ++r)
                c->dst[r] = dotRowQ5K(c->weights + r * rowBytes, c->vec, c->blocksPerRow);
        },
        &ctx);
}

void matVecQ6K(ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& vec     = args.vec;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;

    MatVecQuantCtx ctx { .dst = static_cast<float*>(static_cast<void*>(dst.data())),
        .weights              = weights.data(),
        .vec                  = static_cast<const float*>(static_cast<const void*>(vec.data())),
        .cols                 = cols,
        .blocksPerRow         = cols / gguf::superBlockElements };
    pool.parallelFor(
        rows, minParallelRows,
        [](std::size_t begin, std::size_t end, const void* raw) noexcept {
            const MatVecQuantCtx* c    = static_cast<const MatVecQuantCtx*>(raw);
            const std::size_t rowBytes = c->blocksPerRow * gguf::q6KBlockBytes;
            for (std::size_t r = begin; r < end; ++r)
                c->dst[r] = dotRowQ6K(c->weights + r * rowBytes, c->vec, c->blocksPerRow);
        },
        &ctx);
}

void matVecQ80(ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& vec     = args.vec;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;

    MatVecQuantCtx ctx { .dst = static_cast<float*>(static_cast<void*>(dst.data())),
        .weights              = weights.data(),
        .vec                  = static_cast<const float*>(static_cast<const void*>(vec.data())),
        .cols                 = cols,
        .blocksPerRow         = cols / gguf::q80BlockElements };
    pool.parallelFor(
        rows, minParallelRows,
        [](std::size_t begin, std::size_t end, const void* raw) noexcept {
            const MatVecQuantCtx* c    = static_cast<const MatVecQuantCtx*>(raw);
            const std::size_t rowBytes = c->blocksPerRow * gguf::q80BlockBytes;
            for (std::size_t r = begin; r < end; ++r)
                c->dst[r] = dotRowQ80(c->weights + r * rowBytes, c->vec, c->blocksPerRow);
        },
        &ctx);
}

void matMatF32(ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& x       = args.x;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;
    std::size_t batch                     = args.batch;

    MatMatCtx ctx { .dst = static_cast<float*>(static_cast<void*>(dst.data())),
        .weights         = weights.data(),
        .x               = static_cast<const float*>(static_cast<const void*>(x.data())),
        .rows            = rows,
        .cols            = cols,
        .batch           = batch,
        .blocksPerRow    = 0 };
    pool.parallelFor(
        rows, minParallelRows,
        [](std::size_t begin, std::size_t end, const void* raw) noexcept {
            const MatMatCtx* c = static_cast<const MatMatCtx*>(raw);
            const auto* w      = static_cast<const float*>(static_cast<const void*>(c->weights));
            for (std::size_t r = begin; r < end; ++r) {
                const float* row = w + r * c->cols;
                for (std::size_t t = 0; t < c->batch; ++t)
                    c->dst[t * c->rows + r] = dotF32Sse2(row, c->x + t * c->cols, c->cols);
            }
        },
        &ctx);
}

void fusedSwiGluQ4K(ThreadPool& pool, const ::generic::FusedSwiGluArgs& args) noexcept
{
    std::vector<std::byte>& dst               = args.dst;
    const std::vector<std::byte>& gateWeights = args.gateWeights;
    const std::vector<std::byte>& upWeights   = args.upWeights;
    const std::vector<std::byte>& vec         = args.vec;
    std::size_t rows                          = args.rows;
    std::size_t cols                          = args.cols;

    FusedSwiGluCtx ctx { .dst = static_cast<float*>(static_cast<void*>(dst.data())),
        .gateWeights          = gateWeights.data(),
        .upWeights            = upWeights.data(),
        .vec                  = static_cast<const float*>(static_cast<const void*>(vec.data())),
        .cols                 = cols,
        .blocksPerRow         = cols / gguf::superBlockElements };
    pool.parallelFor(
        rows, minParallelRows,
        [](std::size_t begin, std::size_t end, const void* raw) noexcept {
            const FusedSwiGluCtx* c    = static_cast<const FusedSwiGluCtx*>(raw);
            const std::size_t rowBytes = c->blocksPerRow * gguf::q4KBlockBytes;
            for (std::size_t r = begin; r < end; ++r) {
                const float g = dotRowQ4K(c->gateWeights + r * rowBytes, c->vec, c->blocksPerRow);
                const float u = dotRowQ4K(c->upWeights + r * rowBytes, c->vec, c->blocksPerRow);
                c->dst[r]     = (g / (1.0F + std::exp(-g))) * u;
            }
        },
        &ctx);
}

void rmsNorm(std::vector<std::byte>& dst, const std::vector<std::byte>& x, const std::vector<std::byte>& weight,
    std::size_t count, float eps) noexcept
{
    const auto* xp      = static_cast<const float*>(static_cast<const void*>(x.data()));
    const auto* wp      = static_cast<const float*>(static_cast<const void*>(weight.data()));
    auto* dp            = static_cast<float*>(static_cast<void*>(dst.data()));
    const float sumSq   = dotF32Sse2(xp, xp, count);
    const float invRms  = 1.0F / std::sqrt(sumSq / static_cast<float>(count) + eps);
    const __m128 scaleV = _mm_set1_ps(invRms);
    std::size_t i       = 0;
    for (; i + 4 <= count; i += 4)
        _mm_storeu_ps(dp + i, _mm_mul_ps(_mm_mul_ps(_mm_loadu_ps(xp + i), scaleV), _mm_loadu_ps(wp + i)));
    for (; i < count; ++i)
        dp[i] = xp[i] * invRms * wp[i];
}
void rmsNormBatch(ThreadPool& pool, const ::generic::RmsNormBatchArgs& args) noexcept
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
                const float sumSq   = dotF32Sse2(xp, xp, c->count);
                const float invRms  = 1.0F / std::sqrt(sumSq / static_cast<float>(c->count) + c->eps);
                const __m128 scaleV = _mm_set1_ps(invRms);
                std::size_t i       = 0;
                for (; i + 4 <= c->count; i += 4)
                    _mm_storeu_ps(
                        dp + i, _mm_mul_ps(_mm_mul_ps(_mm_loadu_ps(xp + i), scaleV), _mm_loadu_ps(c->weight + i)));
                for (; i < c->count; ++i)
                    dp[i] = xp[i] * invRms * c->weight[i];
            }
        },
        &ctx);
}
std::uint32_t argmax(ThreadPool& pool, const std::vector<std::byte>& logits, std::size_t count) noexcept
{
    if (count < 4096) {
        return ::generic::argmax(logits, count);
    }

    std::array<float, 64> localMax {};
    std::array<std::uint32_t, 64> localIdx {};
    ArgmaxCtx ctx { .logits = static_cast<const float*>(static_cast<const void*>(logits.data())),
        .count              = count,
        .localMax           = localMax.data(),
        .localIdx           = localIdx.data(),
        .chunkCount         = std::min<std::size_t>(localMax.size(), pool.threadCount()) };
    pool.parallelFor(ctx.chunkCount, 2, &argmaxWorker, &ctx);

    float bestVal         = ctx.localMax[0];
    std::uint32_t bestIdx = ctx.localIdx[0];
    for (std::size_t ch = 1; ch < ctx.chunkCount; ++ch) {
        const bool tieBetter
            = !(ctx.localMax[ch] < bestVal) && !(bestVal < ctx.localMax[ch]) && (ctx.localIdx[ch] < bestIdx);
        if ((ctx.localMax[ch] > bestVal) || tieBetter) {
            bestVal = ctx.localMax[ch];
            bestIdx = ctx.localIdx[ch];
        }
    }
    return bestIdx;
}
#else

/// @satisfies COMP-005-02
void matVecF32(ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept
{
    (void)pool;
    ::generic::matVecF32(args.dst, args.weights, args.vec, args.rows, args.cols);
}
/// @satisfies COMP-005-02
void matVecQ4K(ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept
{
    (void)pool;
    ::generic::matVecQ4K(args.dst, args.weights, args.vec, args.rows, args.cols);
}
/// @satisfies COMP-005-02
void matVecQ5K(ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept
{
    (void)pool;
    ::generic::matVecQ5K(args.dst, args.weights, args.vec, args.rows, args.cols);
}
/// @satisfies COMP-005-02
void matVecQ6K(ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept
{
    (void)pool;
    ::generic::matVecQ6K(args.dst, args.weights, args.vec, args.rows, args.cols);
}
/// @satisfies COMP-005-02
void matVecQ80(ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept
{
    (void)pool;
    ::generic::matVecQ80(args.dst, args.weights, args.vec, args.rows, args.cols);
}
/// @satisfies COMP-005-02
void matMatF32(ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept
{
    (void)pool;
    ::generic::matMatF32(args);
}
/// @satisfies COMP-005-02
void fusedSwiGluQ4K(ThreadPool& pool, const ::generic::FusedSwiGluArgs& args) noexcept
{
    (void)pool;
    ::generic::fusedSwiGluQ4K(args);
}

/// @satisfies COMP-005-02
void rmsNorm(std::vector<std::byte>& dst, const std::vector<std::byte>& x, const std::vector<std::byte>& weight,
    std::size_t count, float eps) noexcept
{
    ::generic::rmsNorm(dst, x, weight, count, eps);
}
/// @satisfies COMP-005-02
void rmsNormBatch(ThreadPool& pool, const ::generic::RmsNormBatchArgs& args) noexcept
{
    (void)pool;
    ::generic::rmsNormBatch(args);
}
/// @satisfies COMP-005-14
std::uint32_t argmax(ThreadPool& pool, const std::vector<std::byte>& logits, std::size_t count) noexcept
{
    (void)pool;
    return ::generic::argmax(logits, count);
}
#endif

} // namespace x86_64::generic
