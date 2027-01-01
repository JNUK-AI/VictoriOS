// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / OCL-001, OCL-002, OCL-003.
#include "OpenCLBackendInternal.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>

/// @brief OpenCL batched sparse attention and QSA pool/selection dispatch.
namespace opencl {

namespace {

using detail::checkedMul;
using detail::floatBytes;
/// @brief Validates common GQA head counts, head dimension, and scale factor.
/// @param[in] numQHeads Query head count.
/// @param[in] numKVHeads Key/value head count.
/// @param[in] headDim Per-head dimension.
/// @param[in] scale Attention logit scale.
/// @return `true` when GQA dimensions and scale are valid.
/// @throws None (noexcept).
/// @satisfies OCL-003-12
[[nodiscard]] bool validGqaHeads(
    std::size_t numQHeads, std::size_t numKVHeads, std::size_t headDim, float scale) noexcept
{
    return (numQHeads != 0) && (numKVHeads != 0) && (headDim != 0) && ((numQHeads % numKVHeads) == 0)
        && std::isfinite(scale);
}
/// @brief Computes overflow-checked float byte count for `a * b`.
/// @param[in] a First factor.
/// @param[in] b Second factor.
/// @return Required byte count, or `std::nullopt` on overflow.
/// @throws None (noexcept).
/// @satisfies OCL-003-12
[[nodiscard]] std::optional<std::size_t> floatBytes2D(std::size_t a, std::size_t b) noexcept
{
    const std::optional<std::size_t> elems = checkedMul(a, b);
    if (!elems)
        return std::nullopt;
    return floatBytes(*elems);
}
/// @brief Computes overflow-checked float byte count for `a * b * c`.
/// @param[in] a First factor.
/// @param[in] b Second factor.
/// @param[in] c Third factor.
/// @return Required byte count, or `std::nullopt` on overflow.
/// @throws None (noexcept).
/// @satisfies OCL-003-12
[[nodiscard]] std::optional<std::size_t> floatBytes3D(std::size_t a, std::size_t b, std::size_t c) noexcept
{
    const std::optional<std::size_t> ab = checkedMul(a, b);
    if (!ab)
        return std::nullopt;
    const std::optional<std::size_t> abc = checkedMul(*ab, c);
    if (!abc)
        return std::nullopt;
    return floatBytes(*abc);
}

/// @brief Validates QSA key-pooling shape and scalar parameters.
/// @param[in] params QSA key-pooling parameters.
/// @return `true` when all QSA key-pooling constraints hold.
/// @throws None (noexcept).
/// @satisfies OCL-003-12
[[nodiscard]] bool validQsaPoolParams(const compute::QsaAppendAndPoolKeysParams& params) noexcept
{
    if ((params.batch == 0) || (params.idxDim == 0) || ((params.idxDim % 2) != 0) || (params.idxDim > 256))
        return false;
    if ((params.compressRatio == 0) || (params.compressRatio > 8) || ((16 % params.compressRatio) != 0))
        return false;
    if ((params.rotaryDim > params.idxDim) || ((params.rotaryDim % 2) != 0))
        return false;
    return (params.thetaBase > 0.0F) && (params.eps > 0.0F);
}
/// @brief Selects the largest divisor of `groupSize` in `[1, 8]` for shared-LDS GQA workgroups (`REQ-008`, `OCL-002`).
/// @details Guarantees every Wave32 in a workgroup shares the same KV head and `numQHeads * 32` divides evenly.
/// @param[in] groupSize Query-to-KV head ratio (`numQHeads / numKVHeads`).
/// @return Workgroup wave count in `[1, 8]`.
/// @throws None (noexcept).
/// @satisfies OCL-003-12
[[nodiscard]] std::size_t selectGqaLocalWaves(std::size_t groupSize) noexcept
{
    for (std::size_t w = std::min<std::size_t>(groupSize, 8U); w > 1U; --w) {
        if ((groupSize % w) == 0U)
            return w;
    }
    return 1U;
}
/// @brief Groups the three QSA pool-scoring kernel handles.
/// @satisfies OCL-003-12
struct QsaScoreKernels {
    ClKernel wmma { nullptr }; ///< RDNA 4 WMMA prefill scorer.
    ClKernel wave32 { nullptr }; ///< RDNA 4 Wave32 decode scorer.
    ClKernel generic { nullptr }; ///< Portable OpenCL 1.2 scorer.
};
/// @brief Enqueues the best available QSA pool-scoring kernel into `queue`.
/// @param[in] api Resolved OpenCL API table.
/// @param[in] queue Active command queue.
/// @param[in] kernels Available QSA scoring kernel handles.
/// @param[in] bufs Resolved `[scores, idxQ, idxKPoolCache]` handles.
/// @param[in] params QSA scoring parameters.
/// @return Empty expected on success, or `compute::ErrorCode::BackendFailure`.
/// @throws None (noexcept).
/// @satisfies OCL-003-12
[[nodiscard]] std::expected<void, compute::ErrorCode> dispatchQsaScorePools(const ApiTable& api, ClCommandQueue queue,
    const QsaScoreKernels& kernels, std::span<const ClMem, 3> bufs,
    const compute::QsaScoreAndSelectTopKParams& params) noexcept
{
    const std::size_t scoreStride = std::max<std::size_t>(1, (params.posStart + params.batch) / params.compressRatio);
    const ClUInt psU              = static_cast<ClUInt>(params.posStart);
    const ClUInt mpU              = static_cast<ClUInt>(scoreStride);
    const ClUInt ihU              = static_cast<ClUInt>(params.idxHeads);
    const ClUInt idU              = static_cast<ClUInt>(params.idxDim);
    const ClUInt crU              = static_cast<ClUInt>(params.compressRatio);
    if ((kernels.wmma != nullptr) && (params.batch >= 8) && ((params.idxDim % 16) == 0)) {
        if (!detail::setArgs(api, kernels.wmma, 0, bufs[0], bufs[1], bufs[2], psU, mpU, ihU, idU, crU,
                static_cast<ClUInt>(params.batch)))
            return std::unexpected(compute::ErrorCode::BackendFailure);
        const std::size_t global[2] { ((scoreStride + 63U) / 64U) * 128U, (params.batch + 31U) / 32U };
        const std::size_t local[2] { 128, 1 };
        if (api.enqueueNDRangeKernel(queue, kernels.wmma, 2, nullptr, global, local, 0, nullptr, nullptr) != clSuccess)
            return std::unexpected(compute::ErrorCode::BackendFailure);
        return {};
    }
    const bool useWave32 = (kernels.wave32 != nullptr) && ((params.idxDim % 128) == 0);
    const ClKernel k     = useWave32 ? kernels.wave32 : kernels.generic;
    if (!detail::setArgs(api, k, 0, bufs[0], bufs[1], bufs[2], psU, mpU, ihU, idU, crU))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    const std::size_t g0 = useWave32 ? (((scoreStride + 3U) / 4U) * 128U) : (((scoreStride + 63U) / 64U) * 64U);
    const std::size_t global[2] { g0, params.batch };
    const std::size_t local[2] { useWave32 ? std::size_t { 128 } : std::size_t { 64 }, 1 };
    if (api.enqueueNDRangeKernel(queue, k, 2, nullptr, global, local, 0, nullptr, nullptr) != clSuccess)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return {};
}
/// @brief Checks whether sparse Split-K FlashDecoding applies to `params`.
/// @param[in] stage1 Sparse Split-K stage-1 kernel.
/// @param[in] combine Split-K combine kernel.
/// @param[in] params Sparse GQA attention parameters.
/// @return `true` when sparse Split-K FlashDecoding applies.
/// @throws None (noexcept).
/// @satisfies OCL-003-16
[[nodiscard]] bool canUseSparseGqaSplitK(
    ClKernel stage1, ClKernel combine, const compute::GqaAttentionSparseParams& params) noexcept
{
    return (stage1 != nullptr) && (combine != nullptr) && (params.headDim == 256) && (params.numQHeads <= 64)
        && (params.maxSelected >= 128);
}
/// @brief Validates QSA pool scoring and top-K selection shape parameters.
/// @param[in] params QSA score-and-select parameters.
/// @return `true` when all shape constraints hold.
/// @throws None (noexcept).
/// @satisfies OCL-003-16
[[nodiscard]] bool validQsaScoreShape(const compute::QsaScoreAndSelectTopKParams& params) noexcept
{
    return (params.batch != 0) && (params.idxHeads != 0) && (params.idxDim != 0) && (params.compressRatio != 0)
        && (params.topK >= params.compressRatio);
}
/// @brief Checks whether four optional byte sizes all hold values.
/// @param[in] a First optional byte count.
/// @param[in] b Second optional byte count.
/// @param[in] c Third optional byte count.
/// @param[in] d Fourth optional byte count.
/// @return `true` when all four optionals hold values.
/// @throws None (noexcept).
/// @satisfies OCL-003-16
[[nodiscard]] bool allFourSizesValid(std::optional<std::size_t> a, std::optional<std::size_t> b,
    std::optional<std::size_t> c, std::optional<std::size_t> d) noexcept
{
    return a.has_value() && b.has_value() && c.has_value() && d.has_value();
}

} // namespace

/// @brief Grows `buf` to hold at least `needBytes`, reallocating on growth.
/// @details `OCL-003-29` discards obsolete scores before growth. Queued commands retain their own references.
/// @param[in] api Resolved OpenCL API table.
/// @param[in] ctx Active OpenCL context.
/// @param[in,out] buf Existing scratch buffer handle.
/// @param[in,out] cap Existing capacity in bytes.
/// @param[in] needBytes Minimum required bytes.
/// @return `true` on success, or `false` on allocation failure.
/// @throws None (noexcept).
/// @satisfies OCL-003-29
bool detail::ensureQsaScratch(
    const ApiTable& api, ClContext ctx, ClMem& buf, std::size_t& cap, std::size_t needBytes) noexcept
{
    if (needBytes <= cap)
        return true;
    const std::size_t newCap = scoreCapacity(cap, needBytes);
    // OpenCL clReleaseMemObject. Subsequent dispatches overwrite every required score.
    if ((buf != nullptr) && (!api.releaseMemObject || (api.releaseMemObject(buf) != clSuccess)))
        return false;
    buf        = nullptr;
    cap        = 0;
    ClInt err  = clSuccess;
    ClMem next = api.createBuffer(ctx, clMemReadWrite, newCap, nullptr, &err);
    if ((err != clSuccess) || (next == nullptr))
        return false;
    buf = next;
    cap = newCap;
    return true;
}

/// @brief Bound the sparse score allocation without shrinking a live buffer.
/// @details `OCL-003-28` limits geometric growth to the next power of two when representable.
/// @param[in] current Existing capacity in bytes.
/// @param[in] required Checked score matrix size in bytes.
/// @return Sufficient capacity without arithmetic wrap.
/// @throws None (noexcept).
/// @satisfies OCL-003-28
std::size_t detail::scoreCapacity(std::size_t current, std::size_t required) noexcept
{
    if (required <= current)
        return current;
    // OCL-003-28. A large jump needs no speculative growth. Guard both doubling and std::bit_ceil.
    constexpr std::size_t half = std::numeric_limits<std::size_t>::max() / 2U;
    if ((current > half) || (required > half + 1U) || (required > current * 2U))
        return required;
    return std::min(current * 2U, std::bit_ceil(required));
}

/// @brief Choose the workgroup size for sparse Split-K decode.
/// @details Group eight query heads that share a cache head on the profiled `Q4_0` shape (`OCL-003-16`).
/// @param[in] params Validated sparse attention dimensions and storage format.
/// @return Number of Wave32 groups per workgroup.
/// @throws None (noexcept).
/// @satisfies OCL-003-16
std::size_t detail::sparseLocalWaves(const compute::GqaAttentionSparseParams& params) noexcept
{
    if ((params.numQHeads == 16U) && (params.numKVHeads == 2U) && (params.headDim == 256U)
        && (params.kvType == compute::KvCacheType::Q4_0) && (params.maxSelected >= 2048U))
        return 8U;
    return std::min<std::size_t>(params.numQHeads, 4U);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::gqaAttentionSparse(
    const compute::GqaAttentionSparseParams& params)
{
    if ((params.maxSelected == 0) || !validGqaHeads(params.numQHeads, params.numKVHeads, params.headDim, params.scale))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::size_t rowBytes = compute::kvCacheRowBytes(params.kvType, params.numKVHeads * params.headDim);

    const std::optional<std::size_t> qBytes = floatBytes2D(params.numQHeads, params.headDim);
    const std::optional<std::size_t> iBytes = checkedMul(params.maxSelected, sizeof(std::uint32_t));
    if (!allFourSizesValid(qBytes, iBytes, rowBytes > 0 ? std::optional<std::size_t>(rowBytes) : std::nullopt,
            std::optional<std::size_t>(1)))
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem b[6] {};
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.out, *qBytes, &b[0] },
            { params.q, *qBytes, &b[1] }, { params.kCache, rowBytes, &b[2] }, { params.vCache, rowBytes, &b[3] },
            { params.selectedIndices, *iBytes, &b[4] }, { params.selectedCount, sizeof(std::uint32_t), &b[5] } });
        !ok)
        return ok;
    const ClUInt nqh  = static_cast<ClUInt>(params.numQHeads);
    const ClUInt nkvh = static_cast<ClUInt>(params.numKVHeads);
    const ClUInt kvt  = static_cast<ClUInt>(params.kvType);
    if (canUseSparseGqaSplitK(m_kGqaSparseSplitKStage1RDNA4, m_kGqaSplitKCombine, params)) {
        const ClUInt splitK          = (params.maxSelected >= 1024) ? 16U : 8U;
        const std::size_t localWaves = detail::sparseLocalWaves(params);
        const std::size_t groupHeads = detail::ceilDiv(params.numQHeads, localWaves) * localWaves;
        if (!detail::setArgs(m_lib.api(), m_kGqaSparseSplitKStage1RDNA4, 0, m_gqaPartialOut, m_gqaPartialMax,
                m_gqaPartialDenom, b[1], b[2], b[3], b[4], b[5], nqh, nkvh, splitK, params.scale, kvt))
            return std::unexpected(compute::ErrorCode::BackendFailure);
        if (const std::expected<void, compute::ErrorCode> ok
            = launch2DWithLocal(m_kGqaSparseSplitKStage1RDNA4, groupHeads * 32, splitK, localWaves * 32, 1);
            !ok)
            return ok;
        if (!detail::setArgs(m_lib.api(), m_kGqaSplitKCombine, 0, b[0], m_gqaPartialOut, m_gqaPartialMax,
                m_gqaPartialDenom, nqh, splitK))
            return std::unexpected(compute::ErrorCode::BackendFailure);
        return launch1DWithLocal(m_kGqaSplitKCombine, params.numQHeads * 32, 32);
    }
    if (!detail::setArgs(m_lib.api(), m_kGqaAttentionSparse, 0, b[0], b[1], b[2], b[3], b[4], b[5], nqh, nkvh,
            static_cast<ClUInt>(params.headDim), params.scale, kvt))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1DWithLocal(m_kGqaAttentionSparse, params.numQHeads * 64, 64);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::gqaAttentionBatchSparse(
    const compute::GqaAttentionBatchSparseParams& params)
{
    if ((params.batch == 0) || (params.maxSelected == 0)
        || !validGqaHeads(params.numQHeads, params.numKVHeads, params.headDim, params.scale))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::size_t rowBytes = compute::kvCacheRowBytes(params.kvType, params.numKVHeads * params.headDim);

    const std::optional<std::size_t> qBytes = floatBytes3D(params.batch, params.numQHeads, params.headDim);
    const std::optional<std::size_t> bm     = checkedMul(params.batch, params.maxSelected);
    const std::optional<std::size_t> iBytes = bm ? checkedMul(*bm, sizeof(std::uint32_t)) : std::nullopt;
    const std::optional<std::size_t> cBytes = checkedMul(params.batch, sizeof(std::uint32_t));
    if (!allFourSizesValid(qBytes, iBytes, cBytes, rowBytes > 0 ? std::optional<std::size_t>(rowBytes) : std::nullopt))
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem b[6] {};
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.out, *qBytes, &b[0] },
            { params.q, *qBytes, &b[1] }, { params.kCache, rowBytes, &b[2] }, { params.vCache, rowBytes, &b[3] },
            { params.selectedIndices, *iBytes, &b[4] }, { params.selectedCounts, *cBytes, &b[5] } });
        !ok)
        return ok;
    const ClUInt msU  = static_cast<ClUInt>(params.maxSelected);
    const ClUInt nqh  = static_cast<ClUInt>(params.numQHeads);
    const ClUInt nkvh = static_cast<ClUInt>(params.numKVHeads);
    const ClUInt kvt  = static_cast<ClUInt>(params.kvType);
    if ((m_kGqaBatchSparseRDNA4 != nullptr) && (params.headDim == 256)) {
        if (!detail::setArgs(m_lib.api(), m_kGqaBatchSparseRDNA4, 0, b[0], b[1], b[2], b[3], b[4], b[5], msU, nqh, nkvh,
                params.scale, kvt))
            return std::unexpected(compute::ErrorCode::BackendFailure);
        const std::size_t localWaves = selectGqaLocalWaves(params.numQHeads / params.numKVHeads);
        return launch2DWithLocal(m_kGqaBatchSparseRDNA4, params.numQHeads * 32, params.batch, localWaves * 32, 1);
    }
    if (!detail::setArgs(m_lib.api(), m_kGqaAttentionBatchSparse, 0, b[0], b[1], b[2], b[3], b[4], b[5], msU, nqh, nkvh,
            static_cast<ClUInt>(params.headDim), params.scale, kvt))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch2DWithLocal(m_kGqaAttentionBatchSparse, params.numQHeads * 64, params.batch, 64, 1);
}

/// @brief Plan raw key storage and completed pools before validating buffer extents.
/// @details `OCL-003-25` uses the in-order queue for both the copy and fused paths.
/// @param[in] params Key shape, absolute position and buffer identities.
/// @return The submission range or no value for invalid dimensions.
/// @throws None (noexcept).
/// @satisfies OCL-003-25
std::optional<detail::KeySubmission> detail::planKeySubmission(
    const compute::QsaAppendAndPoolKeysParams& params) noexcept
{
    constexpr std::size_t limit = std::numeric_limits<ClUInt>::max();
    if (!validQsaPoolParams(params) || (params.posStart > limit) || (params.batch > limit - params.posStart))
        return std::nullopt;
    // OCL-003-25. The first unfinished pool before this append starts the half-open range.
    KeySubmission plan { params.posStart / params.compressRatio,
        (params.posStart + params.batch) / params.compressRatio, std::nullopt };
    if ((params.batch == 1) && (params.idxKRawRing != params.kRaw) && (params.idxKRawRing != params.idxKPoolCache)
        && (params.idxKRawRing != params.kNorm))
        plan.ringOffset = (params.posStart % 16U) * params.idxDim * sizeof(float);
    return plan;
}

std::expected<void, compute::ErrorCode> OpenCLBackend::qsaAppendAndPoolKeys(
    const compute::QsaAppendAndPoolKeysParams& params) noexcept
{
    const std::optional<detail::KeySubmission> plan = detail::planKeySubmission(params);
    if (!plan)
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::size_t numPoolsAfter            = plan->poolEnd;
    const std::optional<std::size_t> poolElems = checkedMul(numPoolsAfter, params.idxDim);
    const std::optional<std::size_t> poolBytes
        = poolElems ? checkedMul(*poolElems, sizeof(std::uint16_t)) : std::nullopt;
    const std::optional<std::size_t> ringBytes = floatBytes2D(16, params.idxDim);
    const std::optional<std::size_t> kRawBytes = floatBytes2D(params.batch, params.idxDim);
    const std::optional<std::size_t> normBytes = floatBytes(params.idxDim);
    if (!allFourSizesValid(poolBytes, ringBytes, kRawBytes, normBytes))
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem b[4] {};
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.idxKPoolCache, *poolBytes, &b[0] }, { params.idxKRawRing, *ringBytes, &b[1] },
            { params.kRaw, *kRawBytes, &b[2] }, { params.kNorm, *normBytes, &b[3] } });
        !ok)
        return ok;
    const std::size_t poolStart = plan->poolStart;
    if ((poolStart == numPoolsAfter) && plan->ringOffset.has_value()) {
        // OCL-003-25. Keep the raw copy behind its projection on the same in-order queue.
        return copyBuffer(params.idxKRawRing, params.kRaw, *kRawBytes, *plan->ringOffset, 0);
    }
    if (poolStart < numPoolsAfter) {
        if (!detail::setArgs(m_lib.api(), m_kQsaPoolKeys, 0, b[0], b[1], b[2], b[3], static_cast<ClUInt>(poolStart),
                static_cast<ClUInt>(params.posStart), static_cast<ClUInt>(params.idxDim),
                static_cast<ClUInt>(params.compressRatio), static_cast<ClUInt>(params.ropePosOffset), params.thetaBase,
                static_cast<ClUInt>(params.rotaryDim), params.eps, static_cast<ClUInt>(plan->ringOffset.has_value())))
            return std::unexpected(compute::ErrorCode::BackendFailure);
        const std::expected<void, compute::ErrorCode> ok
            = launch1DWithLocal(m_kQsaPoolKeys, (numPoolsAfter - poolStart) * 64, 64);
        if (!ok || plan->ringOffset.has_value())
            return ok;
    }
    const std::size_t copyCount = std::min<std::size_t>(params.batch, 16);
    if (!detail::setArgs(m_lib.api(), m_kQsaUpdateRawRing, 0, b[1], b[2], static_cast<ClUInt>(params.posStart),
            static_cast<ClUInt>(params.batch - copyCount), static_cast<ClUInt>(copyCount),
            static_cast<ClUInt>(params.idxDim)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1D(m_kQsaUpdateRawRing, copyCount * params.idxDim);
}

/// @brief Synchronises the command queue before growing the QSA score scratch buffer.
/// @param[in] api Loaded OpenCL function table.
/// @param[in] queue Active command queue.
/// @param[in] curBuf Existing scratch buffer handle.
/// @param[in] curCap Current scratch buffer capacity in bytes.
/// @param[in] needBytes Required scratch buffer capacity in bytes.
/// @throws None (noexcept).
/// @satisfies OCL-003-12
void syncBeforeQsaGrow(
    const ApiTable& api, ClCommandQueue queue, ClMem curBuf, std::size_t curCap, std::size_t needBytes) noexcept
{
    if ((needBytes > curCap) && (curBuf != nullptr) && (queue != nullptr) && api.finish)
        (void)api.finish(queue);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::qsaScoreAndSelectTopK(
    const compute::QsaScoreAndSelectTopKParams& params) noexcept
{
    if (!validQsaScoreShape(params))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::size_t topPools    = params.topK / params.compressRatio;
    const std::size_t maxSelected = topPools * params.compressRatio + (params.compressRatio - 1);
    const std::size_t maxPools    = (params.posStart + params.batch) / params.compressRatio;
    const std::optional<std::size_t> idxBytes
        = checkedMul(params.batch, maxSelected).and_then([](std::size_t n) { return checkedMul(n, 4U); });
    const std::optional<std::size_t> cntBytes = checkedMul(params.batch, sizeof(std::uint32_t));
    const std::optional<std::size_t> qBytes   = floatBytes3D(params.batch, params.idxHeads, params.idxDim);
    const std::optional<std::size_t> poolBytes
        = checkedMul(maxPools, params.idxDim).and_then([](std::size_t n) { return checkedMul(n, 2U); });
    if (!allFourSizesValid(idxBytes, cntBytes, qBytes, poolBytes))
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem b[4] {};
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers(
            { { params.outSelectedIndices, *idxBytes, &b[0] }, { params.outSelectedCounts, *cntBytes, &b[1] },
                { params.idxQ, *qBytes, &b[2] }, { params.idxKPoolCache, *poolBytes, &b[3] } });
        !ok)
        return ok;
    const std::size_t scoreStride = std::max<std::size_t>(1, maxPools);
    if (maxPools > topPools) {
        const std::optional<std::size_t> bytes = floatBytes3D(params.batch, scoreStride, 1U);
        if (!bytes)
            return std::unexpected(compute::ErrorCode::InvalidSize);
        syncBeforeQsaGrow(m_lib.api(), m_queue, m_qsaScoresBuf, m_qsaScoresCap, *bytes);
        if (!detail::ensureQsaScratch(m_lib.api(), m_context, m_qsaScoresBuf, m_qsaScoresCap, *bytes))
            return std::unexpected(compute::ErrorCode::BackendFailure);
        const QsaScoreKernels kernels { m_kQsaScorePoolsWmma, m_kQsaScorePoolsWave32, m_kQsaScorePools };
        const ClMem scoreBufs[3] { m_qsaScoresBuf, b[2], b[3] };
        if (const std::expected<void, compute::ErrorCode> ok
            = dispatchQsaScorePools(m_lib.api(), m_queue, kernels, scoreBufs, params);
            !ok)
            return ok;
    }
    const ClMem scoreArg = (m_qsaScoresBuf != nullptr) ? m_qsaScoresBuf : b[2];
    if (!detail::setArgs(m_lib.api(), m_kQsaSelectTopKPools, 0, b[0], b[1], scoreArg,
            static_cast<ClUInt>(params.posStart), static_cast<ClUInt>(scoreStride),
            static_cast<ClUInt>(params.compressRatio), static_cast<ClUInt>(topPools), static_cast<ClUInt>(maxSelected)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1DWithLocal(m_kQsaSelectTopKPools, params.batch * 256, 256);
}

} // namespace opencl
