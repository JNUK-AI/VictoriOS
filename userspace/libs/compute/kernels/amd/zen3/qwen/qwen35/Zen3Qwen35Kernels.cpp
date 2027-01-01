// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / COMP-003, COMP-005.
#include "amd/zen3/qwen/qwen35/Zen3Qwen35Kernels.hpp"
#include "amd/zen3/Zen3Kernels.hpp"

#include "x86_64/generic/qwen/qwen35/X8664Qwen35Kernels.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <exception>
#include <limits>
#include <vector>

#if defined(__AVX2__) && defined(__FMA__)
#include <immintrin.h>
#define HERALD_HAVE_AMD_ZEN3_AVX2 1
#else
#define HERALD_HAVE_AMD_ZEN3_AVX2 0
#endif

namespace amd::zen3::qwen::qwen35 {

#if HERALD_HAVE_AMD_ZEN3_AVX2

namespace {

/// @brief Context passed to per-head Gated DeltaNet worker slices.
struct DeltaNetCtx {
    float* out; ///< Output batch buffer.
    float* state; ///< Recurrent state buffer.
    std::array<float*, 7> snaps; ///< Optional snapshots after tokens `0..6`.
    const float* q; ///< Query buffer.
    const float* k; ///< Key buffer.
    const float* v; ///< Value buffer.
    const float* decay; ///< Decay buffer.
    const float* beta; ///< Beta buffer.
    std::size_t numHeads; ///< Head count.
    std::size_t headDim; ///< Per-head state dimension.
    std::size_t batch; ///< Token batch size.
};

/// @brief Per-head pointer view for one Gated DeltaNet step.
struct HeadStepView {
    float* hs; ///< Head state matrix `[d, d]`.
    float* oh; ///< Head output vector `[d]`.
    const float* qh; ///< Head query vector `[d]`.
    const float* kh; ///< Head key vector `[d]`.
    const float* vh; ///< Head value vector `[d]`.
    float g; ///< Decay factor.
    float b; ///< Learning rate beta.
    std::size_t d; ///< State dimension.
};

/// @brief Processes scalar tail columns `[startJ, view.d)` for one head step.
/// @param[in] view Per-head state and vector pointers.
/// @param[in] startJ First scalar column index.
/// @throws None (noexcept).
void runHeadStepScalarTail(const HeadStepView& view, std::size_t startJ) noexcept
{
    for (std::size_t j = startJ; j < view.d; ++j) {
        float pred = 0.0F;
        for (std::size_t i = 0; i < view.d; ++i) {
            pred += (view.hs[i * view.d + j] * view.g) * view.kh[i];
        }
        const float bErr = view.b * (view.vh[j] - pred);
        float acc        = 0.0F;
        for (std::size_t i = 0; i < view.d; ++i) {
            const std::size_t idx = i * view.d + j;
            const float sNew      = view.hs[idx] * view.g + bErr * view.kh[i];
            view.hs[idx]          = sNew;
            acc += sNew * view.qh[i];
        }
        view.oh[j] = acc;
    }
}

/// @brief Updates one recurrent head for one token step using 8-wide AVX2+FMA3.
/// @param[in] view Per-head state and vector pointers.
/// @throws None (noexcept).
void runHeadStepAvx2(const HeadStepView& view) noexcept
{
    const __m256 gV = _mm256_set1_ps(view.g);
    const __m256 bV = _mm256_set1_ps(view.b);
    std::size_t j   = 0;
    for (; j + 8 <= view.d; j += 8) {
        __m256 predV = _mm256_setzero_ps();
        for (std::size_t i = 0; i < view.d; ++i) {
            const __m256 kgV = _mm256_set1_ps(view.kh[i] * view.g);
            predV            = _mm256_fmadd_ps(_mm256_loadu_ps(view.hs + i * view.d + j), kgV, predV);
        }
        const __m256 vV    = _mm256_loadu_ps(view.vh + j);
        const __m256 bErrV = _mm256_mul_ps(bV, _mm256_sub_ps(vV, predV));
        __m256 outV        = _mm256_setzero_ps();
        for (std::size_t i = 0; i < view.d; ++i) {
            float* sPtr       = view.hs + i * view.d + j;
            const __m256 kV   = _mm256_set1_ps(view.kh[i]);
            const __m256 qV   = _mm256_set1_ps(view.qh[i]);
            const __m256 sNew = _mm256_fmadd_ps(bErrV, kV, _mm256_mul_ps(_mm256_loadu_ps(sPtr), gV));
            _mm256_storeu_ps(sPtr, sNew);
            outV = _mm256_fmadd_ps(sNew, qV, outV);
        }
        _mm256_storeu_ps(view.oh + j, outV);
    }
    runHeadStepScalarTail(view, j);
}

} // namespace

void gatedDeltaNetStep(x86_64::generic::ThreadPool& pool, const ::generic::DeltaNetStepArgs& args) noexcept
{
    std::vector<std::byte>& out         = args.out;
    std::vector<std::byte>& stateBuf    = args.stateBuf;
    const std::vector<std::byte>& q     = args.q;
    const std::vector<std::byte>& k     = args.k;
    const std::vector<std::byte>& v     = args.v;
    const std::vector<std::byte>& decay = args.decay;
    const std::vector<std::byte>& beta  = args.beta;
    std::size_t numHeads                = args.numHeads;
    std::size_t headDim                 = args.headDim;

    DeltaNetCtx ctx { .out = static_cast<float*>(static_cast<void*>(out.data())),
        .state             = static_cast<float*>(static_cast<void*>(stateBuf.data())),
        .snaps             = {},
        .q                 = static_cast<const float*>(static_cast<const void*>(q.data())),
        .k                 = static_cast<const float*>(static_cast<const void*>(k.data())),
        .v                 = static_cast<const float*>(static_cast<const void*>(v.data())),
        .decay             = static_cast<const float*>(static_cast<const void*>(decay.data())),
        .beta              = static_cast<const float*>(static_cast<const void*>(beta.data())),
        .numHeads          = numHeads,
        .headDim           = headDim,
        .batch             = 1 };
    pool.parallelFor(
        numHeads, 2,
        [](std::size_t begin, std::size_t end, const void* raw) noexcept {
            const DeltaNetCtx* c         = static_cast<const DeltaNetCtx*>(raw);
            const std::size_t stateElems = c->headDim * c->headDim;
            for (std::size_t h = begin; h < end; ++h) {
                runHeadStepAvx2({ c->state + h * stateElems, c->out + h * c->headDim, c->q + h * c->headDim,
                    c->k + h * c->headDim, c->v + h * c->headDim, c->decay[h], c->beta[h], c->headDim });
            }
        },
        &ctx);
}

void gatedDeltaNetBatch(x86_64::generic::ThreadPool& pool, const ::generic::DeltaNetBatchArgs& args) noexcept
{
    std::vector<std::byte>& out         = args.out;
    std::vector<std::byte>& stateBuf    = args.stateBuf;
    const std::vector<std::byte>& q     = args.q;
    const std::vector<std::byte>& k     = args.k;
    const std::vector<std::byte>& v     = args.v;
    const std::vector<std::byte>& decay = args.decay;
    const std::vector<std::byte>& beta  = args.beta;
    std::size_t numHeads                = args.numHeads;
    std::size_t headDim                 = args.headDim;
    std::size_t batch                   = args.batch;

    DeltaNetCtx ctx { .out = static_cast<float*>(static_cast<void*>(out.data())),
        .state             = static_cast<float*>(static_cast<void*>(stateBuf.data())),
        .snaps             = {},
        .q                 = static_cast<const float*>(static_cast<const void*>(q.data())),
        .k                 = static_cast<const float*>(static_cast<const void*>(k.data())),
        .v                 = static_cast<const float*>(static_cast<const void*>(v.data())),
        .decay             = static_cast<const float*>(static_cast<const void*>(decay.data())),
        .beta              = static_cast<const float*>(static_cast<const void*>(beta.data())),
        .numHeads          = numHeads,
        .headDim           = headDim,
        .batch             = batch };
    pool.parallelFor(
        numHeads, 2,
        [](std::size_t begin, std::size_t end, const void* raw) noexcept {
            const DeltaNetCtx* c         = static_cast<const DeltaNetCtx*>(raw);
            const std::size_t hidden     = c->numHeads * c->headDim;
            const std::size_t stateElems = c->headDim * c->headDim;
            for (std::size_t h = begin; h < end; ++h) {
                float* hs = c->state + h * stateElems;
                for (std::size_t t = 0; t < c->batch; ++t) {
                    runHeadStepAvx2({ hs, c->out + t * hidden + h * c->headDim, c->q + t * hidden + h * c->headDim,
                        c->k + t * hidden + h * c->headDim, c->v + t * hidden + h * c->headDim,
                        c->decay[t * c->numHeads + h], c->beta[t * c->numHeads + h], c->headDim });
                }
            }
        },
        &ctx);
}

void gatedDeltaNetBatchSnap(x86_64::generic::ThreadPool& pool, const ::generic::DeltaNetSnapArgs& args) noexcept
{
    std::vector<std::byte>& out                    = args.out;
    std::vector<std::byte>& stateBuf               = args.stateBuf;
    std::span<std::vector<std::byte>* const> snaps = args.snaps;
    const std::vector<std::byte>& q                = args.q;
    const std::vector<std::byte>& k                = args.k;
    const std::vector<std::byte>& v                = args.v;
    const std::vector<std::byte>& decay            = args.decay;
    const std::vector<std::byte>& beta             = args.beta;
    std::size_t numHeads                           = args.numHeads;
    std::size_t headDim                            = args.headDim;
    std::size_t batch                              = args.batch;

    DeltaNetCtx ctx { .out = static_cast<float*>(static_cast<void*>(out.data())),
        .state             = static_cast<float*>(static_cast<void*>(stateBuf.data())),
        .snaps             = {},
        .q                 = static_cast<const float*>(static_cast<const void*>(q.data())),
        .k                 = static_cast<const float*>(static_cast<const void*>(k.data())),
        .v                 = static_cast<const float*>(static_cast<const void*>(v.data())),
        .decay             = static_cast<const float*>(static_cast<const void*>(decay.data())),
        .beta              = static_cast<const float*>(static_cast<const void*>(beta.data())),
        .numHeads          = numHeads,
        .headDim           = headDim,
        .batch             = batch };
    for (std::size_t i = 0; i < snaps.size() && i < ctx.snaps.size(); ++i)
        ctx.snaps[i] = snaps[i] ? static_cast<float*>(static_cast<void*>(snaps[i]->data())) : nullptr;
    pool.parallelFor(
        numHeads, 2,
        [](std::size_t begin, std::size_t end, const void* raw) noexcept {
            const DeltaNetCtx* c         = static_cast<const DeltaNetCtx*>(raw);
            const std::size_t hidden     = c->numHeads * c->headDim;
            const std::size_t stateElems = c->headDim * c->headDim;
            const std::size_t stateBytes = stateElems * sizeof(float);
            for (std::size_t h = begin; h < end; ++h) {
                float* hs = c->state + h * stateElems;
                for (std::size_t t = 0; t < c->batch; ++t) {
                    runHeadStepAvx2({ hs, c->out + t * hidden + h * c->headDim, c->q + t * hidden + h * c->headDim,
                        c->k + t * hidden + h * c->headDim, c->v + t * hidden + h * c->headDim,
                        c->decay[t * c->numHeads + h], c->beta[t * c->numHeads + h], c->headDim });
                    if (t + 1 < c->batch && t < c->snaps.size() && c->snaps[t])
                        std::memcpy(c->snaps[t] + h * stateElems, hs, stateBytes);
                }
            }
        },
        &ctx);
}

#else

/// @satisfies COMP-005-10
void gatedDeltaNetStep(x86_64::generic::ThreadPool& pool, const ::generic::DeltaNetStepArgs& args) noexcept
{
    std::vector<std::byte>& out         = args.out;
    std::vector<std::byte>& stateBuf    = args.stateBuf;
    const std::vector<std::byte>& q     = args.q;
    const std::vector<std::byte>& k     = args.k;
    const std::vector<std::byte>& v     = args.v;
    const std::vector<std::byte>& decay = args.decay;
    const std::vector<std::byte>& beta  = args.beta;
    std::size_t numHeads                = args.numHeads;
    std::size_t headDim                 = args.headDim;
    x86_64::generic::qwen::qwen35::gatedDeltaNetStep(pool, args);
}
/// @satisfies COMP-005-10
void gatedDeltaNetBatch(x86_64::generic::ThreadPool& pool, const ::generic::DeltaNetBatchArgs& args) noexcept
{
    std::vector<std::byte>& out         = args.out;
    std::vector<std::byte>& stateBuf    = args.stateBuf;
    const std::vector<std::byte>& q     = args.q;
    const std::vector<std::byte>& k     = args.k;
    const std::vector<std::byte>& v     = args.v;
    const std::vector<std::byte>& decay = args.decay;
    const std::vector<std::byte>& beta  = args.beta;
    std::size_t numHeads                = args.numHeads;
    std::size_t headDim                 = args.headDim;
    std::size_t batch                   = args.batch;
    x86_64::generic::qwen::qwen35::gatedDeltaNetBatch(pool, args);
}
/// @satisfies COMP-005-10
void gatedDeltaNetBatchSnap(x86_64::generic::ThreadPool& pool, const ::generic::DeltaNetSnapArgs& args) noexcept
{
    std::vector<std::byte>& out                    = args.out;
    std::vector<std::byte>& stateBuf               = args.stateBuf;
    std::span<std::vector<std::byte>* const> snaps = args.snaps;
    const std::vector<std::byte>& q                = args.q;
    const std::vector<std::byte>& k                = args.k;
    const std::vector<std::byte>& v                = args.v;
    const std::vector<std::byte>& decay            = args.decay;
    const std::vector<std::byte>& beta             = args.beta;
    std::size_t numHeads                           = args.numHeads;
    std::size_t headDim                            = args.headDim;
    std::size_t batch                              = args.batch;
    x86_64::generic::qwen::qwen35::gatedDeltaNetBatchSnap(pool, args);
}

#endif

} // namespace amd::zen3::qwen::qwen35

namespace amd::zen3 {

#if HERALD_HAVE_AMD_ZEN3_AVX2

namespace {

/// @brief Horizontal sum of 8 packed floats in an AVX2 register.
[[nodiscard]] inline float hsum256Packed(__m256 v) noexcept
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
[[nodiscard]] inline float dotF32Packed(const float* a, const float* b, std::size_t count) noexcept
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
    float sum = hsum256Packed(_mm256_add_ps(acc0, acc1));
    for (; i < count; ++i) {
        sum += a[i] * b[i];
    }
    return sum;
}

/// @brief Fast AVX2 `exp(x)` via Cody-Waite range reduction and degree-6 polynomial.
[[nodiscard]] inline __m256 exp256Packed(__m256 x) noexcept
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

/// @brief Context for zero-copy span-aware causal GQA attention.
struct PackedAttnCtx {
    float* out; ///< Output buffer `[totalTokens, numQHeads, headDim]`.
    float* q; ///< In-place query buffer.
    float* k; ///< In-place key buffer.
    const float* v; ///< Value buffer.
    const float* qNorm; ///< Per-head Q RMSNorm weight.
    const float* kNorm; ///< Per-head K RMSNorm weight.
    const double* invFreq; ///< Precomputed RoPE inverse frequencies.
    const std::size_t* spanStarts; ///< Per-token span start offset.
    const std::size_t* localPos; ///< Per-token offset inside span.
    std::size_t numQHeads; ///< Query head count.
    std::size_t numKVHeads; ///< KV head count.
    std::size_t headDim; ///< Elements per head (`<= 512`).
    float rmsEps; ///< RMSNorm stability epsilon.
    float scale; ///< Attention scale factor.
};

/// @brief Applies in-place AVX2 RMSNorm and split-half RoPE to one head vector.
void normRopeHeadInPlace(
    float* vec, const float* weight, const float* cs, const float* sn, std::pair<std::size_t, float> hdEps) noexcept
{
    const std::size_t hd = hdEps.first;
    const std::size_t hf = hd / 2U;
    const float invRms   = 1.0F / std::sqrt(dotF32Packed(vec, vec, hd) / static_cast<float>(hd) + hdEps.second);
    const __m256 scaleV  = _mm256_set1_ps(invRms);
    std::size_t d        = 0U;
    for (; d + 8U <= hd; d += 8U) {
        _mm256_storeu_ps(
            vec + d, _mm256_mul_ps(_mm256_mul_ps(_mm256_loadu_ps(vec + d), scaleV), _mm256_loadu_ps(weight + d)));
    }
    for (; d < hd; ++d) {
        vec[d] = vec[d] * invRms * weight[d];
    }
    for (d = 0U; d + 8U <= hf; d += 8U) {
        const __m256 x0 = _mm256_loadu_ps(vec + d);
        const __m256 x1 = _mm256_loadu_ps(vec + d + hf);
        const __m256 cv = _mm256_loadu_ps(cs + d);
        const __m256 sv = _mm256_loadu_ps(sn + d);
        _mm256_storeu_ps(vec + d, _mm256_fmsub_ps(x0, cv, _mm256_mul_ps(x1, sv)));
        _mm256_storeu_ps(vec + d + hf, _mm256_fmadd_ps(x0, sv, _mm256_mul_ps(x1, cv)));
    }
    for (; d < hf; ++d) {
        const float x0 = vec[d];
        const float x1 = vec[d + hf];
        vec[d]         = x0 * cs[d] - x1 * sn[d];
        vec[d + hf]    = x0 * sn[d] + x1 * cs[d];
    }
}

/// @brief Worker Pass 1: in-place query/key RMSNorm and RoPE over `[begin, end)` packed tokens.
void packedAttnPrepWorker(std::size_t begin, std::size_t end, const void* raw) noexcept
{
    const PackedAttnCtx& c = *static_cast<const PackedAttnCtx*>(raw);
    const std::size_t hf   = c.headDim / 2U;
    alignas(32) float cs[256] {};
    alignas(32) float sn[256] {};
    const std::pair<std::size_t, float> hdEps { c.headDim, c.rmsEps };
    for (std::size_t t = begin; t < end; ++t) {
        const double pos = static_cast<double>(c.localPos[t]);
        for (std::size_t j = 0U; j < hf; ++j) {
            const double ang = pos * c.invFreq[j];
            cs[j]            = static_cast<float>(std::cos(ang));
            sn[j]            = static_cast<float>(std::sin(ang));
        }
        float* qt = c.q + t * c.numQHeads * c.headDim;
        float* kt = c.k + t * c.numKVHeads * c.headDim;
        for (std::size_t h = 0U; h < c.numQHeads; ++h) {
            normRopeHeadInPlace(qt + h * c.headDim, c.qNorm, cs, sn, hdEps);
        }
        for (std::size_t h = 0U; h < c.numKVHeads; ++h) {
            normRopeHeadInPlace(kt + h * c.headDim, c.kNorm, cs, sn, hdEps);
        }
    }
}

/// @brief Accumulates `weight * vRow` into `outAcc` using AVX2 with scalar tail.
void accumWeightedVPacked(float* outAcc, const float* vRow, float weight, std::size_t hd) noexcept
{
    const __m256 wv = _mm256_set1_ps(weight);
    std::size_t d   = 0U;
    for (; d + 8U <= hd; d += 8U) {
        _mm256_store_ps(outAcc + d, _mm256_fmadd_ps(_mm256_loadu_ps(vRow + d), wv, _mm256_load_ps(outAcc + d)));
    }
    for (; d < hd; ++d) {
        outAcc[d] += vRow[d] * weight;
    }
}

/// @brief Evaluates 2-pass AVX2 softmax attention for one `(token, head)` pair.
void attendPackedHead(const PackedAttnCtx& c, std::size_t idx, float* scores, float* outAcc) noexcept
{
    const std::size_t grp   = c.numQHeads / c.numKVHeads;
    const std::size_t kvDim = c.numKVHeads * c.headDim;
    const std::size_t t     = idx / c.numQHeads;
    const std::size_t kvh   = (idx % c.numQHeads) / grp;
    const std::size_t s0    = c.spanStarts[t];
    const std::size_t len   = c.localPos[t] + 1U;
    const float* qh         = c.q + idx * c.headDim;
    float* oh               = c.out + idx * c.headDim;
    std::fill_n(outAcc, c.headDim, 0.0F);
    float maxScore = -std::numeric_limits<float>::infinity();
    for (std::size_t s = 0U; s < len; ++s) {
        const float sc = dotF32Packed(qh, c.k + (s0 + s) * kvDim + kvh * c.headDim, c.headDim) * c.scale;
        scores[s]      = sc;
        maxScore       = (sc > maxScore) ? sc : maxScore;
    }
    const __m256 maxV = _mm256_set1_ps(maxScore);
    float denom       = 0.0F;
    std::size_t s     = 0U;
    for (; s + 8U <= len; s += 8U) {
        alignas(32) float ws[8];
        const __m256 wv = exp256Packed(_mm256_sub_ps(_mm256_loadu_ps(scores + s), maxV));
        _mm256_store_ps(ws, wv);
        denom += hsum256Packed(wv);
        for (std::size_t j = 0U; j < 8U; ++j) {
            accumWeightedVPacked(outAcc, c.v + (s0 + s + j) * kvDim + kvh * c.headDim, ws[j], c.headDim);
        }
    }
    for (; s < len; ++s) {
        const float w = std::exp(scores[s] - maxScore);
        denom += w;
        accumWeightedVPacked(outAcc, c.v + (s0 + s) * kvDim + kvh * c.headDim, w, c.headDim);
    }
    const float inv = (denom > 0.0F) ? (1.0F / denom) : 0.0F;
    for (std::size_t d = 0U; d < c.headDim; ++d) {
        oh[d] = outAcc[d] * inv;
    }
}

/// @brief Zero-allocation online-softmax AVX2 attention for spans with `len > 2048`.
void attendPackedHeadOnline(const PackedAttnCtx& c, std::size_t idx, float* outAcc) noexcept
{
    const std::size_t grp   = c.numQHeads / c.numKVHeads;
    const std::size_t kvDim = c.numKVHeads * c.headDim;
    const std::size_t t     = idx / c.numQHeads;
    const std::size_t kvh   = (idx % c.numQHeads) / grp;
    const std::size_t s0    = c.spanStarts[t];
    const std::size_t len   = c.localPos[t] + 1U;
    const float* qh         = c.q + idx * c.headDim;
    float* oh               = c.out + idx * c.headDim;
    std::fill_n(outAcc, c.headDim, 0.0F);
    float maxScore = -std::numeric_limits<float>::infinity();
    float denom    = 0.0F;
    for (std::size_t s = 0U; s < len; ++s) {
        const float sc = dotF32Packed(qh, c.k + (s0 + s) * kvDim + kvh * c.headDim, c.headDim) * c.scale;
        float w        = 0.0F;
        if (sc > maxScore) {
            const float alpha   = std::exp(maxScore - sc);
            const __m256 alphaV = _mm256_set1_ps(alpha);
            denom               = denom * alpha + 1.0F;
            maxScore            = sc;
            w                   = 1.0F;
            std::size_t d       = 0U;
            for (; d + 8U <= c.headDim; d += 8U) {
                _mm256_store_ps(outAcc + d, _mm256_mul_ps(_mm256_load_ps(outAcc + d), alphaV));
            }
            for (; d < c.headDim; ++d) {
                outAcc[d] *= alpha;
            }
        } else {
            w = std::exp(sc - maxScore);
            denom += w;
        }
        accumWeightedVPacked(outAcc, c.v + (s0 + s) * kvDim + kvh * c.headDim, w, c.headDim);
    }
    const float inv = (denom > 0.0F) ? (1.0F / denom) : 0.0F;
    for (std::size_t d = 0U; d < c.headDim; ++d) {
        oh[d] = outAcc[d] * inv;
    }
}

/// @brief Worker Pass 2: causal GQA over `[begin, end)` `(token, head)` items.
void packedAttnCoreWorker(std::size_t begin, std::size_t end, const void* raw) noexcept
{
    const PackedAttnCtx& c = *static_cast<const PackedAttnCtx*>(raw);
    alignas(32) float outAcc[512] {};
    alignas(32) float stackScores[2048] {};
    for (std::size_t idx = begin; idx < end; ++idx) {
        const std::size_t len = c.localPos[idx / c.numQHeads] + 1U;
        if (len <= 2048U) {
            attendPackedHead(c, idx, stackScores, outAcc);
        } else {
            attendPackedHeadOnline(c, idx, outAcc);
        }
    }
}

} // namespace

/// @satisfies COMP-005-10
std::expected<void, compute::ErrorCode> packedCausalAttention(x86_64::generic::ThreadPool& pool,
    PackedCausalAttnBuffers& bufs, const compute::PackedCausalAttnParams& params, std::size_t totalTokens) noexcept
{
    const std::size_t hf = params.headDim / 2U;
    double invFreq[256] {};
    for (std::size_t j = 0U; j < hf; ++j) {
        invFreq[j] = 1.0
            / std::pow(static_cast<double>(params.ropeFreqBase),
                (2.0 * static_cast<double>(j)) / static_cast<double>(params.headDim));
    }
    std::vector<std::size_t> spanStarts;
    std::vector<std::size_t> localPos;
    try {
        spanStarts.resize(totalTokens);
        localPos.resize(totalTokens);
    } catch (const std::exception&) {
        return std::unexpected(compute::ErrorCode::BackendFailure);
    }
    for (const compute::PackedSpan& sp : params.spans) {
        for (std::size_t i = 0U; i < sp.length; ++i) {
            spanStarts[sp.start + i] = sp.start;
            localPos[sp.start + i]   = i;
        }
    }
    const PackedAttnCtx ctx { .out = static_cast<float*>(static_cast<void*>(bufs.out.data())),
        .q                         = static_cast<float*>(static_cast<void*>(bufs.q.data())),
        .k                         = static_cast<float*>(static_cast<void*>(bufs.k.data())),
        .v                         = static_cast<const float*>(static_cast<const void*>(bufs.v.data())),
        .qNorm                     = static_cast<const float*>(static_cast<const void*>(bufs.qNorm.data())),
        .kNorm                     = static_cast<const float*>(static_cast<const void*>(bufs.kNorm.data())),
        .invFreq                   = invFreq,
        .spanStarts                = spanStarts.data(),
        .localPos                  = localPos.data(),
        .numQHeads                 = params.numQHeads,
        .numKVHeads                = params.numKVHeads,
        .headDim                   = params.headDim,
        .rmsEps                    = params.rmsEps,
        .scale                     = 1.0F / std::sqrt(static_cast<float>(params.headDim)) };
    pool.parallelFor(totalTokens, 2U, &packedAttnPrepWorker, &ctx);
    pool.parallelFor(totalTokens * params.numQHeads, 2U, &packedAttnCoreWorker, &ctx);
    return {};
}

#else

/// @satisfies COMP-005-10
std::expected<void, compute::ErrorCode> packedCausalAttention([[maybe_unused]] x86_64::generic::ThreadPool& pool,
    [[maybe_unused]] PackedCausalAttnBuffers& bufs, [[maybe_unused]] const compute::PackedCausalAttnParams& params,
    [[maybe_unused]] std::size_t totalTokens) noexcept
{
    return std::unexpected(compute::ErrorCode::NotSupported);
}

#endif

} // namespace amd::zen3
