// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / COMP-003, COMP-005.
#include "x86_64/generic/qwen/qwen35/X8664Qwen35Kernels.hpp"

#include "generic/qwen/qwen35/Qwen35Kernels.hpp"

#include <array>
#include <cstring>

#if defined(__x86_64__) || defined(_M_X64)
#include <emmintrin.h> // System V AMD64 ABI mandatory SSE2 baseline.
#define HERALD_HAVE_X86_64_SSE2 1
#else
#define HERALD_HAVE_X86_64_SSE2 0
#endif

namespace x86_64::generic::qwen::qwen35 {

#if HERALD_HAVE_X86_64_SSE2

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

/// @brief Updates one recurrent head for one token step using SSE2.
/// @param[in] view Per-head state and vector pointers.
/// @throws None (noexcept).
void runHeadStepSse2(const HeadStepView& view) noexcept
{
    const __m128 gV = _mm_set1_ps(view.g);
    const __m128 bV = _mm_set1_ps(view.b);
    std::size_t j   = 0;
    for (; j + 4 <= view.d; j += 4) {
        __m128 predV = _mm_setzero_ps();
        for (std::size_t i = 0; i < view.d; ++i) {
            const __m128 kgV = _mm_set1_ps(view.kh[i] * view.g);
            const __m128 sV  = _mm_loadu_ps(view.hs + i * view.d + j);
            predV            = _mm_add_ps(predV, _mm_mul_ps(sV, kgV));
        }
        const __m128 vV    = _mm_loadu_ps(view.vh + j);
        const __m128 bErrV = _mm_mul_ps(bV, _mm_sub_ps(vV, predV));
        __m128 outV        = _mm_setzero_ps();
        for (std::size_t i = 0; i < view.d; ++i) {
            float* sPtr       = view.hs + i * view.d + j;
            const __m128 kV   = _mm_set1_ps(view.kh[i]);
            const __m128 qV   = _mm_set1_ps(view.qh[i]);
            const __m128 sNew = _mm_add_ps(_mm_mul_ps(_mm_loadu_ps(sPtr), gV), _mm_mul_ps(bErrV, kV));
            _mm_storeu_ps(sPtr, sNew);
            outV = _mm_add_ps(outV, _mm_mul_ps(sNew, qV));
        }
        _mm_storeu_ps(view.oh + j, outV);
    }
    runHeadStepScalarTail(view, j);
}

} // namespace

void gatedDeltaNetStep(ThreadPool& pool, const ::generic::DeltaNetStepArgs& args) noexcept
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
                runHeadStepSse2({ c->state + h * stateElems, c->out + h * c->headDim, c->q + h * c->headDim,
                    c->k + h * c->headDim, c->v + h * c->headDim, c->decay[h], c->beta[h], c->headDim });
            }
        },
        &ctx);
}

void gatedDeltaNetBatch(ThreadPool& pool, const ::generic::DeltaNetBatchArgs& args) noexcept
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
                    runHeadStepSse2({ hs, c->out + t * hidden + h * c->headDim, c->q + t * hidden + h * c->headDim,
                        c->k + t * hidden + h * c->headDim, c->v + t * hidden + h * c->headDim,
                        c->decay[t * c->numHeads + h], c->beta[t * c->numHeads + h], c->headDim });
                }
            }
        },
        &ctx);
}

void gatedDeltaNetBatchSnap(ThreadPool& pool, const ::generic::DeltaNetSnapArgs& args) noexcept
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
    for (std::size_t i = 0; (i < snaps.size()) && (i < ctx.snaps.size()); ++i)
        ctx.snaps[i] = (snaps[i] != nullptr) ? static_cast<float*>(static_cast<void*>(snaps[i]->data())) : nullptr;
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
                    runHeadStepSse2({ hs, c->out + t * hidden + h * c->headDim, c->q + t * hidden + h * c->headDim,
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

/// @satisfies COMP-005-04
void gatedDeltaNetStep(ThreadPool& pool, const ::generic::DeltaNetStepArgs& args) noexcept
{
    (void)pool;
    ::generic::qwen::qwen35::gatedDeltaNetStep(args);
}
/// @satisfies COMP-005-04
void gatedDeltaNetBatch(ThreadPool& pool, const ::generic::DeltaNetBatchArgs& args) noexcept
{
    (void)pool;
    ::generic::qwen::qwen35::gatedDeltaNetBatch(args);
}
/// @satisfies COMP-005-04
void gatedDeltaNetBatchSnap(ThreadPool& pool, const ::generic::DeltaNetSnapArgs& args) noexcept
{
    (void)pool;
    ::generic::qwen::qwen35::gatedDeltaNetBatchSnap(args);
}

#endif

} // namespace x86_64::generic::qwen::qwen35
