// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / COMP-002, COMP-003, COMP-005.
#include "amd/zen3/Zen3Kernels.hpp"

#include "generic/CoreKernels.hpp"
#include "generic/qwen/qwen35/Qwen35Kernels.hpp"
#include "gguf/Quant.hpp"
#include "x86_64/generic/X8664Kernels.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <exception>
#include <vector>

#if defined(__AVX2__) && defined(__FMA__) && defined(__F16C__)
#include <immintrin.h>
#define HERALD_HAVE_AMD_ZEN3_AVX2 1
#else
#define HERALD_HAVE_AMD_ZEN3_AVX2 0
#endif

/// @brief AMD Zen 3 register-blocked `Q8_0` GEMM and parallel elementwise kernels.
namespace amd::zen3 {

#if HERALD_HAVE_AMD_ZEN3_AVX2

namespace {

inline constexpr std::size_t q80GemmMr       = 6U;
inline constexpr std::size_t q80GemmKbBlocks = 8U;
inline constexpr std::size_t q80GemmKbCols   = q80GemmKbBlocks * gguf::q80BlockElements;
inline constexpr std::size_t q80GemmWStride  = q80GemmKbCols + 8U;
inline constexpr std::size_t q80GemmTBlock   = 128U;
inline constexpr std::size_t q80GemmPw16     = 16U;
inline constexpr std::size_t q80GemmPw8      = 8U;
inline constexpr std::size_t q80MaxPanels    = q80GemmTBlock / q80GemmPw16;
inline constexpr std::size_t q80MinParRows   = 16U;
inline constexpr std::size_t siluChunkElems  = 256U;
inline constexpr std::size_t packChunkCols   = 64U;

/// @brief Fast AVX2 `exp(x)` via Cody-Waite reduction and degree-6 polynomial (`< 2e-7` rel err).
/// @param[in] x Input vector of 8 floats.
/// @return Approximate `exp(x)` lane-wise.
/// @throws None (noexcept).
[[nodiscard]] inline __m256 exp256PsGemm(__m256 x) noexcept
{
    x = _mm256_max_ps(_mm256_set1_ps(-88.3762626647949F), _mm256_min_ps(_mm256_set1_ps(88.3762626647949F), x));
    const __m256 n = _mm256_round_ps(
        _mm256_mul_ps(x, _mm256_set1_ps(1.4426950408889634F)), _MM_FROUND_TO_NEAREST_INT | _MM_FROUND_NO_EXC);
    const __m256 rf = _mm256_fmadd_ps(
        n, _mm256_set1_ps(-1.4286068203094172e-6F), _mm256_fmadd_ps(n, _mm256_set1_ps(-0.693145751953125F), x));
    __m256 p            = _mm256_fmadd_ps(_mm256_set1_ps(0.0013888889F), rf, _mm256_set1_ps(0.0083333333F));
    p                   = _mm256_fmadd_ps(p, rf, _mm256_set1_ps(0.0416666667F));
    p                   = _mm256_fmadd_ps(p, rf, _mm256_set1_ps(0.1666666667F));
    p                   = _mm256_fmadd_ps(p, rf, _mm256_set1_ps(0.5F));
    p                   = _mm256_fmadd_ps(p, rf, _mm256_set1_ps(1.0F));
    p                   = _mm256_fmadd_ps(p, rf, _mm256_set1_ps(1.0F));
    const __m256i exp2n = _mm256_slli_epi32(_mm256_add_epi32(_mm256_cvtps_epi32(n), _mm256_set1_epi32(127)), 23);
    return _mm256_mul_ps(p, _mm256_castsi256_ps(exp2n));
}

/// @brief Horizontal sum of 8 packed floats in an AVX2 register.
/// @param[in] v 256-bit float vector.
/// @return Sum of all 8 lanes.
/// @throws None (noexcept).
[[nodiscard]] inline float hsum256Gemm(__m256 v) noexcept
{
    const __m128 lo = _mm256_castps256_ps128(v);
    const __m128 hi = _mm256_extractf128_ps(v, 1);
    __m128 sum      = _mm_add_ps(lo, hi);
    __m128 shuf     = _mm_shuffle_ps(sum, sum, _MM_SHUFFLE(2, 3, 0, 1));
    sum             = _mm_add_ps(sum, shuf);
    shuf            = _mm_movehl_ps(shuf, sum);
    sum             = _mm_add_ss(sum, shuf);
    return _mm_cvtss_f32(sum);
}

/// @brief AVX2+FMA3 dot product of two contiguous float arrays.
/// @param[in] a First float pointer.
/// @param[in] b Second float pointer.
/// @param[in] count Element count.
/// @return Inner product.
/// @throws None (noexcept).
[[nodiscard]] inline float dotF32Gemm(const float* a, const float* b, std::size_t count) noexcept
{
    __m256 acc0   = _mm256_setzero_ps();
    __m256 acc1   = _mm256_setzero_ps();
    std::size_t i = 0U;
    for (; i + 16U <= count; i += 16U) {
        acc0 = _mm256_fmadd_ps(_mm256_loadu_ps(a + i), _mm256_loadu_ps(b + i), acc0);
        acc1 = _mm256_fmadd_ps(_mm256_loadu_ps(a + i + 8U), _mm256_loadu_ps(b + i + 8U), acc1);
    }
    for (; i + 8U <= count; i += 8U) {
        acc0 = _mm256_fmadd_ps(_mm256_loadu_ps(a + i), _mm256_loadu_ps(b + i), acc0);
    }
    float sum = hsum256Gemm(_mm256_add_ps(acc0, acc1));
    for (; i < count; ++i) {
        sum += a[i] * b[i];
    }
    return sum;
}

/// @brief Converts 8 signed bytes from low 64 bits of `x` into 8 floats.
/// @param[in] x 128-bit vector containing signed bytes.
/// @return 256-bit float vector.
/// @throws None (noexcept).
[[nodiscard]] inline __m256 i8Low8ToF32Gemm(__m128i x) noexcept
{
    return _mm256_cvtepi32_ps(_mm256_cvtepi8_epi32(x));
}

/// @brief Decodes one raw `Q8_0` block of 32 elements directly into FP32 output.
/// @param[in] rawBlk Pointer to 34-byte packed `Q8_0` block (`fp16` scale + 32 `int8_t` quants).
/// @param[out] dst Destination pointer for 32 floats.
/// @throws None (noexcept).
inline void decodeQ80BlockRaw(const std::byte* rawBlk, float* dst) noexcept
{
    std::uint16_t dBits = 0U;
    std::memcpy(&dBits, rawBlk, sizeof(dBits));
    const __m256 dV  = _mm256_set1_ps(_cvtsh_ss(dBits));
    const __m128i lo = _mm_loadu_si128(static_cast<const __m128i*>(static_cast<const void*>(rawBlk + 2U)));
    const __m128i hi = _mm_loadu_si128(static_cast<const __m128i*>(static_cast<const void*>(rawBlk + 18U)));
    _mm256_storeu_ps(dst + 0U, _mm256_mul_ps(i8Low8ToF32Gemm(lo), dV));
    _mm256_storeu_ps(dst + 8U, _mm256_mul_ps(i8Low8ToF32Gemm(_mm_srli_si128(lo, 8)), dV));
    _mm256_storeu_ps(dst + 16U, _mm256_mul_ps(i8Low8ToF32Gemm(hi), dV));
    _mm256_storeu_ps(dst + 24U, _mm256_mul_ps(i8Low8ToF32Gemm(_mm_srli_si128(hi, 8)), dV));
}

/// @brief Shared context for packed-X `Q8_0` GEMM worker threads.
struct Q80GemmCtx {
    float* dst; ///< Output buffer (`batch * rows`).
    const std::byte* weights; ///< `Q8_0` weight bytes.
    const float* xPack; ///< Packed activation panels.
    std::size_t rows; ///< Output row count.
    std::size_t cols; ///< Inner dimension.
    std::size_t blocksPerRow; ///< `Q8_0` blocks per row.
    std::size_t tBase; ///< Starting token index for current block.
    std::size_t tBlock; ///< Active tokens in current block.
    std::size_t panelWidth; ///< Panel width (`8` or `16`).
};

/// @brief Context for parallel column-chunked `x` panel packing.
struct PackXCtx {
    float* xPack; ///< Destination packed panels.
    const float* x; ///< Source matrix (`tBlock * cols`).
    std::size_t cols; ///< Inner dimension.
    std::size_t tBlock; ///< Active tokens in block.
    std::size_t panelWidth; ///< Panel width (`8` or `16`).
};

/// @brief Worker callback packing `[begin, end)` column chunks into `PW`-wide K-major panels.
/// @param[in] begin First chunk index.
/// @param[in] end One-past-last chunk index.
/// @param[in] raw Opaque pointer to `PackXCtx`.
/// @throws None (noexcept).
void packXWorker(std::size_t begin, std::size_t end, const void* raw) noexcept
{
    const PackXCtx& c           = *static_cast<const PackXCtx*>(raw);
    const std::size_t k0        = begin * packChunkCols;
    const std::size_t k1        = std::min(c.cols, end * packChunkCols);
    const std::size_t numPanels = (c.tBlock / c.panelWidth) + (((c.tBlock % c.panelWidth) != 0U) ? 1U : 0U);
    for (std::size_t p = 0U; p < numPanels; ++p) {
        const std::size_t tn = std::min(c.panelWidth, c.tBlock - p * c.panelWidth);
        float* panel         = c.xPack + p * c.cols * c.panelWidth;
        for (std::size_t k = k0; k < k1; ++k) {
            float* dstRow = panel + k * c.panelWidth;
            for (std::size_t j = 0U; j < tn; ++j) {
                dstRow[j] = c.x[(p * c.panelWidth + j) * c.cols + k];
            }
            for (std::size_t j = tn; j < c.panelWidth; ++j) {
                dstRow[j] = 0.0F;
            }
        }
    }
}

/// @brief Decodes up to 6 `Q8_0` weight rows for one `K`-tile into L1-resident padded scratch.
/// @param[in] ctx GEMM context.
/// @param[in] row0 Starting output row.
/// @param[in] rn Valid row count (`1..6`).
/// @param[in] b0 Starting block index along `K`.
/// @param[out] wTile Destination `[6][q80GemmWStride]` scratch buffer.
/// @throws None (noexcept).
void decodeQ80Tile6(const Q80GemmCtx& ctx, std::size_t row0, std::size_t rn, std::size_t b0, float* wTile) noexcept
{
    const std::size_t rowBytes = ctx.blocksPerRow * gguf::q80BlockBytes;
    const std::size_t bCount   = std::min(q80GemmKbBlocks, ctx.blocksPerRow - b0);
    for (std::size_t rr = 0U; rr < rn; ++rr) {
        const std::byte* srcRow = ctx.weights + (row0 + rr) * rowBytes;
        float* dstRow           = wTile + rr * q80GemmWStride;
        for (std::size_t b = 0U; b < bCount; ++b) {
            decodeQ80BlockRaw(srcRow + (b0 + b) * gguf::q80BlockBytes, dstRow + b * gguf::q80BlockElements);
        }
    }
}

/// @brief Zero-spill 6×16 AVX2+FMA micro-kernel (12 accumulators + 2 X + 1 W broadcast = 15 256-bit vectors).
/// @param[in] wTile Decoded weights `[6][q80GemmWStride]`.
/// @param[in] xp Packed X panel pointer (`[kLen][16]`).
/// @param[in] kLen Number of columns in tile.
/// @param[in,out] acc Output tile `[6][16]`.
/// @throws None (noexcept).
void gemmKernel6x16(const float* wTile, const float* xp, std::size_t kLen, float* acc) noexcept
{
    __m256 c00 = _mm256_loadu_ps(acc + 0U), c01 = _mm256_loadu_ps(acc + 8U);
    __m256 c10 = _mm256_loadu_ps(acc + 16U), c11 = _mm256_loadu_ps(acc + 24U);
    __m256 c20 = _mm256_loadu_ps(acc + 32U), c21 = _mm256_loadu_ps(acc + 40U);
    __m256 c30 = _mm256_loadu_ps(acc + 48U), c31 = _mm256_loadu_ps(acc + 56U);
    __m256 c40 = _mm256_loadu_ps(acc + 64U), c41 = _mm256_loadu_ps(acc + 72U);
    __m256 c50 = _mm256_loadu_ps(acc + 80U), c51 = _mm256_loadu_ps(acc + 88U);
    for (std::size_t k = 0U; k < kLen; ++k) {
        const __m256 x0 = _mm256_loadu_ps(xp + k * 16U);
        const __m256 x1 = _mm256_loadu_ps(xp + k * 16U + 8U);
        __m256 w        = _mm256_broadcast_ss(wTile + 0U * q80GemmWStride + k);
        c00             = _mm256_fmadd_ps(w, x0, c00);
        c01             = _mm256_fmadd_ps(w, x1, c01);
        w               = _mm256_broadcast_ss(wTile + 1U * q80GemmWStride + k);
        c10             = _mm256_fmadd_ps(w, x0, c10);
        c11             = _mm256_fmadd_ps(w, x1, c11);
        w               = _mm256_broadcast_ss(wTile + 2U * q80GemmWStride + k);
        c20             = _mm256_fmadd_ps(w, x0, c20);
        c21             = _mm256_fmadd_ps(w, x1, c21);
        w               = _mm256_broadcast_ss(wTile + 3U * q80GemmWStride + k);
        c30             = _mm256_fmadd_ps(w, x0, c30);
        c31             = _mm256_fmadd_ps(w, x1, c31);
        w               = _mm256_broadcast_ss(wTile + 4U * q80GemmWStride + k);
        c40             = _mm256_fmadd_ps(w, x0, c40);
        c41             = _mm256_fmadd_ps(w, x1, c41);
        w               = _mm256_broadcast_ss(wTile + 5U * q80GemmWStride + k);
        c50             = _mm256_fmadd_ps(w, x0, c50);
        c51             = _mm256_fmadd_ps(w, x1, c51);
    }
    _mm256_storeu_ps(acc + 0U, c00);
    _mm256_storeu_ps(acc + 8U, c01);
    _mm256_storeu_ps(acc + 16U, c10);
    _mm256_storeu_ps(acc + 24U, c11);
    _mm256_storeu_ps(acc + 32U, c20);
    _mm256_storeu_ps(acc + 40U, c21);
    _mm256_storeu_ps(acc + 48U, c30);
    _mm256_storeu_ps(acc + 56U, c31);
    _mm256_storeu_ps(acc + 64U, c40);
    _mm256_storeu_ps(acc + 72U, c41);
    _mm256_storeu_ps(acc + 80U, c50);
    _mm256_storeu_ps(acc + 88U, c51);
}

/// @brief 6×8 AVX2+FMA micro-kernel using 6 256-bit vector accumulators across `kLen` steps.
/// @param[in] wTile Decoded weights `[6][q80GemmWStride]`.
/// @param[in] xp Packed X panel pointer (`[kLen][8]`).
/// @param[in] kLen Number of columns in tile.
/// @param[in,out] acc Output tile `[6][8]`.
/// @throws None (noexcept).
void gemmKernel6x8(const float* wTile, const float* xp, std::size_t kLen, float* acc) noexcept
{
    __m256 c0 = _mm256_loadu_ps(acc + 0U);
    __m256 c1 = _mm256_loadu_ps(acc + 8U);
    __m256 c2 = _mm256_loadu_ps(acc + 16U);
    __m256 c3 = _mm256_loadu_ps(acc + 24U);
    __m256 c4 = _mm256_loadu_ps(acc + 32U);
    __m256 c5 = _mm256_loadu_ps(acc + 40U);
    for (std::size_t k = 0U; k < kLen; ++k) {
        const __m256 x0 = _mm256_loadu_ps(xp + k * 8U);
        c0              = _mm256_fmadd_ps(_mm256_broadcast_ss(wTile + 0U * q80GemmWStride + k), x0, c0);
        c1              = _mm256_fmadd_ps(_mm256_broadcast_ss(wTile + 1U * q80GemmWStride + k), x0, c1);
        c2              = _mm256_fmadd_ps(_mm256_broadcast_ss(wTile + 2U * q80GemmWStride + k), x0, c2);
        c3              = _mm256_fmadd_ps(_mm256_broadcast_ss(wTile + 3U * q80GemmWStride + k), x0, c3);
        c4              = _mm256_fmadd_ps(_mm256_broadcast_ss(wTile + 4U * q80GemmWStride + k), x0, c4);
        c5              = _mm256_fmadd_ps(_mm256_broadcast_ss(wTile + 5U * q80GemmWStride + k), x0, c5);
    }
    _mm256_storeu_ps(acc + 0U, c0);
    _mm256_storeu_ps(acc + 8U, c1);
    _mm256_storeu_ps(acc + 16U, c2);
    _mm256_storeu_ps(acc + 24U, c3);
    _mm256_storeu_ps(acc + 32U, c4);
    _mm256_storeu_ps(acc + 40U, c5);
}

/// @brief Scatters accumulated panel tile values into row-major `[batch][rows]` output.
/// @param[in] ctx GEMM context.
/// @param[in] row0 Starting output row.
/// @param[in] rn Valid row count.
/// @param[in] pIdx Panel index in current token block.
/// @param[in] acc Tile accumulator buffer.
/// @throws None (noexcept).
void scatterGemmPanel(
    const Q80GemmCtx& ctx, std::size_t row0, std::size_t rn, std::size_t pIdx, const float* acc) noexcept
{
    const std::size_t pw = ctx.panelWidth;
    const std::size_t tn = std::min(pw, ctx.tBlock - pIdx * pw);
    for (std::size_t rr = 0U; rr < rn; ++rr) {
        for (std::size_t j = 0U; j < tn; ++j) {
            ctx.dst[(ctx.tBase + pIdx * pw + j) * ctx.rows + (row0 + rr)] = acc[rr * pw + j];
        }
    }
}

/// @brief Worker callback running register-blocked `Q8_0` GEMM over `[begin, end)` rows.
/// @param[in] begin First row index.
/// @param[in] end One-past-last row index.
/// @param[in] raw Opaque pointer to `Q80GemmCtx`.
/// @throws None (noexcept).
void matMatQ80GemmWorker(std::size_t begin, std::size_t end, const void* raw) noexcept
{
    const Q80GemmCtx& ctx       = *static_cast<const Q80GemmCtx*>(raw);
    const std::size_t pw        = ctx.panelWidth;
    const std::size_t numPanels = (ctx.tBlock / pw) + (((ctx.tBlock % pw) != 0U) ? 1U : 0U);
    alignas(32) float wTile[q80GemmMr * q80GemmWStride] {};
    alignas(32) float yTile[q80MaxPanels * q80GemmMr * q80GemmPw16] {};

    for (std::size_t r = begin; r < end; r += q80GemmMr) {
        const std::size_t rn = std::min(q80GemmMr, end - r);
        std::memset(yTile, 0, numPanels * q80GemmMr * pw * sizeof(float));
        for (std::size_t b0 = 0U; b0 < ctx.blocksPerRow; b0 += q80GemmKbBlocks) {
            const std::size_t k0   = b0 * gguf::q80BlockElements;
            const std::size_t kLen = std::min(q80GemmKbCols, ctx.cols - k0);
            decodeQ80Tile6(ctx, r, rn, b0, wTile);
            for (std::size_t p = 0U; p < numPanels; ++p) {
                const float* xp = ctx.xPack + (p * ctx.cols + k0) * pw;
                float* acc      = yTile + p * q80GemmMr * pw;
                if (pw == q80GemmPw16) {
                    gemmKernel6x16(wTile, xp, kLen, acc);
                } else {
                    gemmKernel6x8(wTile, xp, kLen, acc);
                }
            }
        }
        for (std::size_t p = 0U; p < numPanels; ++p) {
            scatterGemmPanel(ctx, r, rn, p, yTile + p * q80GemmMr * pw);
        }
    }
}

/// @brief Context for parallel AVX2 split-half RoPE across tokens.
struct RopeBatchCtx {
    float* dst; ///< Output buffer (`batch * numHeads * headDim`).
    const float* src; ///< Input buffer (`batch * numHeads * headDim`).
    const double* invFreq; ///< Precomputed inverse frequencies (`rotaryDim / 2`).
    std::size_t numHeads; ///< Heads per token.
    std::size_t headDim; ///< Elements per head.
    std::size_t posStart; ///< Starting token position.
    std::size_t rotaryDim; ///< Rotated prefix width.
};

/// @brief Applies precomputed cos/sin split-half rotation to one token's heads.
/// @param[in] c RoPE batch context.
/// @param[in] t Token index in batch.
/// @param[in] csBuf Precomputed cosines (`half` elements).
/// @param[in] snBuf Precomputed sines (`half` elements).
/// @throws None (noexcept).
void applyRopeTokenAvx2(const RopeBatchCtx& c, std::size_t t, const float* csBuf, const float* snBuf) noexcept
{
    const std::size_t half   = c.rotaryDim / 2U;
    const std::size_t stride = c.numHeads * c.headDim;
    for (std::size_t h = 0U; h < c.numHeads; ++h) {
        const float* sp = c.src + t * stride + h * c.headDim;
        float* dp       = c.dst + t * stride + h * c.headDim;
        std::size_t j   = 0U;
        for (; j + 8U <= half; j += 8U) {
            const __m256 x0 = _mm256_loadu_ps(sp + j);
            const __m256 x1 = _mm256_loadu_ps(sp + j + half);
            const __m256 cs = _mm256_loadu_ps(csBuf + j);
            const __m256 sn = _mm256_loadu_ps(snBuf + j);
            _mm256_storeu_ps(dp + j, _mm256_fmsub_ps(x0, cs, _mm256_mul_ps(x1, sn)));
            _mm256_storeu_ps(dp + j + half, _mm256_fmadd_ps(x0, sn, _mm256_mul_ps(x1, cs)));
        }
        for (; j < half; ++j) {
            const float x0 = sp[j];
            const float x1 = sp[j + half];
            dp[j]          = x0 * csBuf[j] - x1 * snBuf[j];
            dp[j + half]   = x0 * snBuf[j] + x1 * csBuf[j];
        }
        for (std::size_t d = c.rotaryDim; d < c.headDim; ++d) {
            dp[d] = sp[d];
        }
    }
}

/// @brief Worker callback for parallel AVX2 split-half RoPE.
/// @param[in] begin First token index.
/// @param[in] end One-past-last token index.
/// @param[in] raw Opaque pointer to `RopeBatchCtx`.
/// @throws None (noexcept).
void ropeBatchWorker(std::size_t begin, std::size_t end, const void* raw) noexcept
{
    const RopeBatchCtx& c  = *static_cast<const RopeBatchCtx*>(raw);
    const std::size_t half = c.rotaryDim / 2U;
    alignas(32) float csBuf[256] {};
    alignas(32) float snBuf[256] {};
    for (std::size_t t = begin; t < end; ++t) {
        const double pos = static_cast<double>(c.posStart + t);
        for (std::size_t j = 0U; j < half; ++j) {
            const double angle = pos * c.invFreq[j];
            csBuf[j]           = static_cast<float>(std::cos(angle));
            snBuf[j]           = static_cast<float>(std::sin(angle));
        }
        applyRopeTokenAvx2(c, t, csBuf, snBuf);
    }
}

/// @brief Context for parallel AVX2 per-head RMSNorm.
struct HeadNormCtx {
    float* dst; ///< Output buffer (`numHeads * headDim`).
    const float* src; ///< Input buffer (`numHeads * headDim`).
    const float* weight; ///< Shared scale weight (`headDim`).
    std::size_t headDim; ///< Elements per head.
    float eps; ///< Stability epsilon.
};

/// @brief Worker callback for parallel AVX2 per-head RMSNorm.
/// @param[in] begin First head index.
/// @param[in] end One-past-last head index.
/// @param[in] raw Opaque pointer to `HeadNormCtx`.
/// @throws None (noexcept).
void headRmsNormWorker(std::size_t begin, std::size_t end, const void* raw) noexcept
{
    const HeadNormCtx& c = *static_cast<const HeadNormCtx*>(raw);
    for (std::size_t h = begin; h < end; ++h) {
        const float* sp     = c.src + h * c.headDim;
        float* dp           = c.dst + h * c.headDim;
        const float sumSq   = dotF32Gemm(sp, sp, c.headDim);
        const float invRms  = 1.0F / std::sqrt(sumSq / static_cast<float>(c.headDim) + c.eps);
        const __m256 scaleV = _mm256_set1_ps(invRms);
        std::size_t d       = 0U;
        for (; d + 8U <= c.headDim; d += 8U) {
            _mm256_storeu_ps(
                dp + d, _mm256_mul_ps(_mm256_mul_ps(_mm256_loadu_ps(sp + d), scaleV), _mm256_loadu_ps(c.weight + d)));
        }
        for (; d < c.headDim; ++d) {
            dp[d] = sp[d] * invRms * c.weight[d];
        }
    }
}

/// @brief Context for parallel AVX2 batched residual-add and RMSNorm.
struct AddNormBatchCtx {
    float* residual; ///< In-place residual buffer (`batch * count`).
    float* normOut; ///< Normalised output buffer (`batch * count`).
    const float* delta; ///< Delta input buffer (`batch * count`).
    const float* weight; ///< Scale weight (`count`).
    std::size_t count; ///< Row width.
    float eps; ///< Stability epsilon.
};

/// @brief Worker callback for parallel AVX2 fused residual-add and RMSNorm.
/// @param[in] begin First token index.
/// @param[in] end One-past-last token index.
/// @param[in] raw Opaque pointer to `AddNormBatchCtx`.
/// @throws None (noexcept).
void addRmsNormBatchWorker(std::size_t begin, std::size_t end, const void* raw) noexcept
{
    const AddNormBatchCtx& c = *static_cast<const AddNormBatchCtx*>(raw);
    for (std::size_t t = begin; t < end; ++t) {
        float* rp       = c.residual + t * c.count;
        float* np       = c.normOut + t * c.count;
        const float* dp = c.delta + t * c.count;
        __m256 sumV     = _mm256_setzero_ps();
        std::size_t i   = 0U;
        for (; i + 8U <= c.count; i += 8U) {
            const __m256 v = _mm256_add_ps(_mm256_loadu_ps(rp + i), _mm256_loadu_ps(dp + i));
            _mm256_storeu_ps(rp + i, v);
            sumV = _mm256_fmadd_ps(v, v, sumV);
        }
        float sumSq = hsum256Gemm(sumV);
        for (; i < c.count; ++i) {
            const float v = rp[i] + dp[i];
            rp[i]         = v;
            sumSq += v * v;
        }
        const float invRms  = 1.0F / std::sqrt(sumSq / static_cast<float>(c.count) + c.eps);
        const __m256 scaleV = _mm256_set1_ps(invRms);
        for (i = 0U; i + 8U <= c.count; i += 8U) {
            _mm256_storeu_ps(
                np + i, _mm256_mul_ps(_mm256_mul_ps(_mm256_loadu_ps(rp + i), scaleV), _mm256_loadu_ps(c.weight + i)));
        }
        for (; i < c.count; ++i) {
            np[i] = rp[i] * invRms * c.weight[i];
        }
    }
}

/// @brief Context for parallel chunked SiLU multiply.
struct SiluMulCtx {
    float* dst; ///< Output buffer.
    const float* gate; ///< Gate buffer.
    const float* up; ///< Up buffer.
    std::size_t count; ///< Total element count.
};

/// @brief Worker callback for parallel AVX2 chunked SiLU multiply.
/// @param[in] begin First chunk index.
/// @param[in] end One-past-last chunk index.
/// @param[in] raw Opaque pointer to `SiluMulCtx`.
/// @throws None (noexcept).
void siluMulWorker(std::size_t begin, std::size_t end, const void* raw) noexcept
{
    const SiluMulCtx& c  = *static_cast<const SiluMulCtx*>(raw);
    const std::size_t i0 = begin * siluChunkElems;
    const std::size_t i1 = std::min(c.count, end * siluChunkElems);
    const __m256 oneV    = _mm256_set1_ps(1.0F);
    const __m256 zeroV   = _mm256_setzero_ps();
    std::size_t i        = i0;
    for (; i + 8U <= i1; i += 8U) {
        const __m256 g = _mm256_loadu_ps(c.gate + i);
        const __m256 u = _mm256_loadu_ps(c.up + i);
        const __m256 d = _mm256_add_ps(oneV, exp256PsGemm(_mm256_sub_ps(zeroV, g)));
        _mm256_storeu_ps(c.dst + i, _mm256_mul_ps(_mm256_div_ps(g, d), u));
    }
    for (; i < i1; ++i) {
        const float g = c.gate[i];
        c.dst[i]      = (g / (1.0F + std::exp(-g))) * c.up[i];
    }
}

} // namespace

/// @satisfies COMP-005-15
void matMatQ80(x86_64::generic::ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept
{
    if (args.batch == 1U) {
        amd::zen3::matVecQ80(pool, { args.dst, args.weights, args.x, args.rows, args.cols });
        return;
    }
    const std::size_t panelWidth = (args.batch <= q80GemmPw8) ? q80GemmPw8 : q80GemmPw16;
    const std::size_t maxBlock   = std::min(q80GemmTBlock, args.batch);
    const std::size_t numPanels  = (maxBlock / panelWidth) + (((maxBlock % panelWidth) != 0U) ? 1U : 0U);
    const std::size_t needed     = numPanels * args.cols * panelWidth;
    thread_local std::vector<float> xPack;
    try {
        if (xPack.size() < needed) {
            xPack.resize(needed);
        }
    } catch (const std::exception&) {
        x86_64::generic::matMatQ80(pool, args);
        return;
    }
    const float* xPtr = static_cast<const float*>(static_cast<const void*>(args.x.data()));
    float* dstPtr     = static_cast<float*>(static_cast<void*>(args.dst.data()));

    for (std::size_t tBase = 0U; tBase < args.batch; tBase += q80GemmTBlock) {
        const std::size_t tBlock = std::min(q80GemmTBlock, args.batch - tBase);
        const PackXCtx packCtx { xPack.data(), xPtr + tBase * args.cols, args.cols, tBlock, panelWidth };
        const std::size_t kChunks = (args.cols / packChunkCols) + (((args.cols % packChunkCols) != 0U) ? 1U : 0U);
        pool.parallelFor(kChunks, (tBlock >= 16U) ? 4U : (kChunks + 1U), &packXWorker, &packCtx);
        Q80GemmCtx ctx { .dst = dstPtr,
            .weights          = args.weights.data(),
            .xPack            = xPack.data(),
            .rows             = args.rows,
            .cols             = args.cols,
            .blocksPerRow     = args.cols / gguf::q80BlockElements,
            .tBase            = tBase,
            .tBlock           = tBlock,
            .panelWidth       = panelWidth };
        pool.parallelFor(args.rows, q80MinParRows, &matMatQ80GemmWorker, &ctx);
    }
    if (xPack.capacity() > 4U * 1024U * 1024U) {
        std::vector<float>().swap(xPack);
    }
}

/// @satisfies COMP-005-15
void ropeBatch(x86_64::generic::ThreadPool& pool, const ::generic::RopeBatchArgs& args) noexcept
{
    const std::size_t half = args.rotaryDim / 2U;
    if (half > 256U) {
        ::generic::ropeBatch(args);
        return;
    }
    double invFreq[256] {};
    for (std::size_t j = 0U; j < half; ++j) {
        const double exponent = (2.0 * static_cast<double>(j)) / static_cast<double>(args.rotaryDim);
        invFreq[j]            = 1.0 / std::pow(static_cast<double>(args.thetaBase), exponent);
    }
    RopeBatchCtx ctx { .dst = static_cast<float*>(static_cast<void*>(args.dst.data())),
        .src                = static_cast<const float*>(static_cast<const void*>(args.src.data())),
        .invFreq            = invFreq,
        .numHeads           = args.numHeads,
        .headDim            = args.headDim,
        .posStart           = args.posStart,
        .rotaryDim          = args.rotaryDim };
    pool.parallelFor(args.batch, 2U, &ropeBatchWorker, &ctx);
}

/// @satisfies COMP-005-15
void headRmsNorm(x86_64::generic::ThreadPool& pool, const ::generic::HeadRmsNormArgs& args) noexcept
{
    HeadNormCtx ctx { .dst = static_cast<float*>(static_cast<void*>(args.dst.data())),
        .src               = static_cast<const float*>(static_cast<const void*>(args.src.data())),
        .weight            = static_cast<const float*>(static_cast<const void*>(args.weight.data())),
        .headDim           = args.headDim,
        .eps               = args.eps };
    pool.parallelFor(args.numHeads, 4U, &headRmsNormWorker, &ctx);
}

/// @satisfies COMP-005-15
void addRmsNormBatch(x86_64::generic::ThreadPool& pool, const ::generic::AddRmsNormBatchArgs& args) noexcept
{
    AddNormBatchCtx ctx { .residual = static_cast<float*>(static_cast<void*>(args.residual.data())),
        .normOut                    = static_cast<float*>(static_cast<void*>(args.normOut.data())),
        .delta                      = static_cast<const float*>(static_cast<const void*>(args.delta.data())),
        .weight                     = static_cast<const float*>(static_cast<const void*>(args.weight.data())),
        .count                      = args.count,
        .eps                        = args.eps };
    pool.parallelFor(args.batch, 2U, &addRmsNormBatchWorker, &ctx);
}

/// @satisfies COMP-005-15
void siluMul(x86_64::generic::ThreadPool& pool, std::vector<std::byte>& dst, const std::vector<std::byte>& gate,
    const std::vector<std::byte>& up, std::size_t count) noexcept
{
    SiluMulCtx ctx { .dst = static_cast<float*>(static_cast<void*>(dst.data())),
        .gate             = static_cast<const float*>(static_cast<const void*>(gate.data())),
        .up               = static_cast<const float*>(static_cast<const void*>(up.data())),
        .count            = count };
    const std::size_t chunks = (count / siluChunkElems) + (((count % siluChunkElems) != 0U) ? 1U : 0U);
    pool.parallelFor(chunks, 4U, &siluMulWorker, &ctx);
}

#else

/// @satisfies COMP-005-15
void matMatQ80(x86_64::generic::ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept
{
    x86_64::generic::matMatQ80(pool, args);
}

/// @satisfies COMP-005-15
void ropeBatch([[maybe_unused]] x86_64::generic::ThreadPool& pool, const ::generic::RopeBatchArgs& args) noexcept
{
    ::generic::ropeBatch(args);
}

/// @satisfies COMP-005-15
void headRmsNorm([[maybe_unused]] x86_64::generic::ThreadPool& pool, const ::generic::HeadRmsNormArgs& args) noexcept
{
    ::generic::qwen::qwen35::headRmsNorm(args);
}

/// @satisfies COMP-005-15
void addRmsNormBatch(
    [[maybe_unused]] x86_64::generic::ThreadPool& pool, const ::generic::AddRmsNormBatchArgs& args) noexcept
{
    ::generic::qwen::qwen35::addRmsNormBatch(args);
}

/// @satisfies COMP-005-15
void siluMul([[maybe_unused]] x86_64::generic::ThreadPool& pool, std::vector<std::byte>& dst,
    const std::vector<std::byte>& gate, const std::vector<std::byte>& up, std::size_t count) noexcept
{
    ::generic::siluMul(dst, gate, up, count);
}

#endif

} // namespace amd::zen3
