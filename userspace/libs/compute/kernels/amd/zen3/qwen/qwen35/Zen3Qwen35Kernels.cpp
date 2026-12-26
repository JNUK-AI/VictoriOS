// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / COMP-003, COMP-005.
#include "amd/zen3/qwen/qwen35/Zen3Qwen35Kernels.hpp"

#include "x86_64/generic/qwen/qwen35/X8664Qwen35Kernels.hpp"

#include <array>
#include <cstring>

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
