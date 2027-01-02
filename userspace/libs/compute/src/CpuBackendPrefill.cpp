// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / COMP-001, COMP-002, COMP-003, COMP-005.
#include "CpuBackendInternal.hpp"
#include "compute/HostQuant.hpp"

#include "amd/zen3/Zen3Kernels.hpp"
#include "amd/zen3/qwen/qwen35/Zen3Qwen35Kernels.hpp"
#include "generic/CoreKernels.hpp"
#include "generic/QuantKernels.hpp"
#include "generic/qwen/qwen35/Qwen35Kernels.hpp"
#include "x86_64/generic/X8664Kernels.hpp"
#include "x86_64/generic/qwen/qwen35/X8664Qwen35Kernels.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>
#include <vector>

/// @brief Batched prefill attention, QSA key pooling, and sparse GQA dispatch.
namespace compute {

namespace {

/// @brief Context for multi-threaded batched quantized GQA attention.
/// @satisfies COMP-003-06
struct GqaBatchQuantCtx {
    float* outPtr; ///< Output float pointer.
    const float* qPtr; ///< Query float pointer.
    const std::byte* kPtr; ///< Key cache byte pointer.
    const std::byte* vPtr; ///< Value cache byte pointer.
    std::size_t numQHeads; ///< Query head count.
    std::size_t groupSize; ///< Query heads per KV head.
    std::size_t headDim; ///< Head dimension.
    std::size_t rowBytes; ///< Bytes per cache row.
    std::size_t headBytes; ///< Bytes per cache head.
    std::size_t posStart; ///< Starting sequence position.
    std::size_t batch { 1 }; ///< Active token count in batch.
    float scale; ///< Score scale factor.
    KvCacheType kvType; ///< KV cache format.
    bool causal { true }; ///< When `false`, tokens attend bidirectionally across the full batch.
};

/// @brief Worker callback for batched quantized GQA over `[begin, end)` `(batch, head)` items.
/// @param[in] begin First item index.
/// @param[in] end One-past-last item index.
/// @param[in] raw Opaque pointer to `GqaBatchQuantCtx`.
/// @throws None (noexcept).
/// @satisfies COMP-003-06
void gqaBatchQuantWorker(std::size_t begin, std::size_t end, const void* raw) noexcept
{
    const GqaBatchQuantCtx* c = static_cast<const GqaBatchQuantCtx*>(raw);
    std::vector<float> scratch(c->headDim * 2);
    for (std::size_t idx = begin; idx < end; ++idx) {
        const std::size_t b      = idx / c->numQHeads;
        const std::size_t h      = idx % c->numQHeads;
        const std::size_t seqLen = c->causal ? (c->posStart + b + 1U) : (c->posStart + c->batch);
        detail::runGqaHeadQuant({ c->outPtr + idx * c->headDim, c->qPtr + idx * c->headDim, c->kPtr, c->vPtr,
            h / c->groupSize, c->headDim, c->rowBytes, c->headBytes, seqLen, c->scale, c->kvType, scratch.data() });
    }
}

/// @brief Applies RMSNorm and RoPE to one pooled QSA key vector and writes FP16 output.
/// @param[out] dst Output FP16 key slice (`params.idxDim` elements).
/// @param[in,out] tmp Pooled FP32 key vector (normalised and rotated in place).
/// @param[in] normPtr RMSNorm scale weights.
/// @param[in] bStart Starting sequence position of the pooled block.
/// @param[in] params QSA pooling parameters.
/// @throws None (noexcept).
/// @satisfies COMP-003-06
void normRopeStoreQsaBlock(std::uint16_t* dst, std::vector<float>& tmp, const float* normPtr, std::size_t bStart,
    const QsaAppendAndPoolKeysParams& params) noexcept
{
    const float invCr = 1.0F / static_cast<float>(params.compressRatio);
    float sumSq       = 0.0F;
    for (std::size_t d = 0; d < params.idxDim; ++d) {
        tmp[d] *= invCr;
        sumSq += tmp[d] * tmp[d];
    }
    const float invRms = 1.0F / std::sqrt(sumSq / static_cast<float>(params.idxDim) + params.eps);
    for (std::size_t d = 0; d < params.idxDim; ++d) {
        tmp[d] = tmp[d] * invRms * normPtr[d];
    }
    const std::size_t rot     = (params.rotaryDim == 0) ? params.idxDim : params.rotaryDim;
    const std::size_t halfRot = rot / 2;
    const float ropePos       = static_cast<float>(bStart + params.ropePosOffset);
    for (std::size_t i = 0; i < halfRot; ++i) {
        const float angle = ropePos / std::pow(params.thetaBase, static_cast<float>(2 * i) / static_cast<float>(rot));
        const float ca = std::cos(angle), sa = std::sin(angle);

        const float x0   = tmp[i];
        const float x1   = tmp[halfRot + i];
        tmp[i]           = x0 * ca - x1 * sa;
        tmp[halfRot + i] = x0 * sa + x1 * ca;
    }
    for (std::size_t d = 0; d < params.idxDim; ++d) {
        dst[d] = gguf::float32ToFp16(tmp[d]);
    }
}

/// @brief Pools completed QSA key blocks, applies RMSNorm and RoPE, and updates the raw ring.
/// @param[out] poolPtr FP16 pooled key cache pointer.
/// @param[in,out] ringPtr 16-slot FP32 raw key ring pointer.
/// @param[in] kPtr Newly appended FP32 raw keys.
/// @param[in] normPtr RMSNorm scale weights.
/// @param[in] params QSA pooling parameters.
/// @throws None (noexcept).
/// @satisfies COMP-003-06
void runQsaPoolKeys(std::uint16_t* poolPtr, float* ringPtr, const float* kPtr, const float* normPtr,
    const QsaAppendAndPoolKeysParams& params) noexcept
{
    const std::size_t endPos        = params.posStart + params.batch;
    const std::size_t numPoolsAfter = endPos / params.compressRatio;
    std::vector<float> tmp(params.idxDim);
    for (std::size_t b = params.posStart / params.compressRatio; b < numPoolsAfter; ++b) {
        const std::size_t bStart = b * params.compressRatio;
        const std::size_t bEnd   = bStart + params.compressRatio;
        if ((bEnd <= params.posStart) || (bEnd > endPos)) {
            continue;
        }
        std::fill(tmp.begin(), tmp.end(), 0.0F);
        for (std::size_t m = bStart; m < bEnd; ++m) {
            const float* src = (m < params.posStart) ? (ringPtr + (m & 15U) * params.idxDim)
                                                     : (kPtr + (m - params.posStart) * params.idxDim);
            for (std::size_t d = 0; d < params.idxDim; ++d) {
                tmp[d] += src[d];
            }
        }
        normRopeStoreQsaBlock(poolPtr + b * params.idxDim, tmp, normPtr, bStart, params);
    }
    const std::size_t startCopy = (params.batch > 16) ? (params.batch - 16) : 0;
    for (std::size_t t = startCopy; t < params.batch; ++t) {
        std::memcpy(ringPtr + ((params.posStart + t) & 15U) * params.idxDim, kPtr + t * params.idxDim,
            params.idxDim * sizeof(float));
    }
}

/// @brief Comparator ranking QSA pooled blocks by descending score, then ascending block ID.
/// @param[in] a First `(score, blockId)` entry.
/// @param[in] b Second `(score, blockId)` entry.
/// @return `true` when `a` ranks ahead of `b`.
/// @throws None (noexcept).
/// @satisfies COMP-003-06
[[nodiscard]] bool compareQsaScore(
    const std::pair<float, std::uint32_t>& a, const std::pair<float, std::uint32_t>& b) noexcept
{
    if ((a.first > b.first) || (a.first < b.first))
        return a.first > b.first;
    return a.second < b.second;
}

/// @brief Validates QSA key pooling shape and scalar parameters.
/// @param[in] params QSA pooling parameters.
/// @return `true` when valid.
/// @throws None (noexcept).
/// @satisfies COMP-003-06
[[nodiscard]] bool isValidQsaPoolParams(const QsaAppendAndPoolKeysParams& params) noexcept
{
    const bool okDims = !detail::anyZero({ params.batch, params.idxDim }) && ((params.idxDim % 2) == 0);
    const bool okRatio
        = (params.compressRatio > 0) && (params.compressRatio <= 8) && ((16 % params.compressRatio) == 0);
    const bool okRot = (params.rotaryDim <= params.idxDim) && ((params.rotaryDim % 2) == 0);
    return okDims && okRatio && okRot && detail::isValidPositiveFloat(params.thetaBase)
        && detail::isValidPositiveFloat(params.eps);
}

/// @brief Scores pooled QSA blocks and selects top-K token indices for one query token.
/// @param[out] dst Output token index slice.
/// @param[in] qTok Query slice for one token (`idxHeads * idxDim` floats).
/// @param[in] poolPtr FP16 pooled key cache pointer.
/// @param[in] seqLen Active causal sequence length for this token.
/// @param[in] params QSA scoring parameters.
/// @return Number of selected token indices written to `dst`.
/// @throws None (noexcept).
/// @satisfies COMP-003-06
[[nodiscard]] std::uint32_t scoreAndSelectQsaToken(std::uint32_t* dst, const float* qTok, const std::uint16_t* poolPtr,
    std::size_t seqLen, const QsaScoreAndSelectTopKParams& params) noexcept
{
    const std::size_t topPools = params.topK / params.compressRatio;
    const std::size_t numPools = seqLen / params.compressRatio;
    const std::size_t tailLen  = seqLen % params.compressRatio;
    if (numPools <= topPools) {
        for (std::size_t p = 0; p < seqLen; ++p) {
            dst[p] = static_cast<std::uint32_t>(p);
        }
        return static_cast<std::uint32_t>(seqLen);
    }
    const float invSqrt = 1.0F / std::sqrt(static_cast<float>(params.idxDim));
    std::vector<std::pair<float, std::uint32_t>> scored(numPools);
    for (std::size_t b = 0; b < numPools; ++b) {
        const std::uint16_t* kRow = poolPtr + b * params.idxDim;
        float sum                 = 0.0F;
        for (std::size_t h = 0; h < params.idxHeads; ++h) {
            const float* qh = qTok + h * params.idxDim;
            float d         = 0.0F;
            for (std::size_t i = 0; i < params.idxDim; ++i) {
                d += qh[i] * gguf::fp16ToFloat32(kRow[i]);
            }
            if (d > 0.0F) {
                sum += d;
            }
        }
        scored[b] = { sum * invSqrt, static_cast<std::uint32_t>(b) };
    }
    std::partial_sort(
        scored.begin(), scored.begin() + static_cast<std::ptrdiff_t>(topPools), scored.end(), &compareQsaScore);
    std::vector<std::uint32_t> picked(topPools);
    for (std::size_t i = 0; i < topPools; ++i) {
        picked[i] = scored[i].second;
    }
    std::sort(picked.begin(), picked.end());
    std::size_t outPos = 0;
    for (const std::uint32_t b : picked) {
        const std::uint32_t base = b * static_cast<std::uint32_t>(params.compressRatio);
        for (std::size_t m = 0; m < params.compressRatio; ++m) {
            dst[outPos++] = base + static_cast<std::uint32_t>(m);
        }
    }
    const std::uint32_t tailBase = static_cast<std::uint32_t>(numPools * params.compressRatio);
    for (std::size_t m = 0; m < tailLen; ++m) {
        dst[outPos++] = tailBase + static_cast<std::uint32_t>(m);
    }
    return static_cast<std::uint32_t>(outPos);
}

/// @brief Read-only view of a packed KV cache buffer for sparse attention reference decoding.
/// @satisfies COMP-003-06
struct KvOracleView {
    const std::byte* cache; ///< Base byte pointer to packed KV cache.
    std::size_t rowBytes; ///< Byte stride between token rows.
    std::size_t headBytes; ///< Byte stride between heads inside a row.
    KvCacheType kvType; ///< Active KV cache storage format.
};

/// @brief Reads one dequantized KV cache element for reference validation.
/// @param[in] view Packed KV cache view.
/// @param[in] pos Token position index.
/// @param[in] kvh KV head index.
/// @param[in] d Element offset inside the head.
/// @return Dequantized floating-point element value.
/// @throws None (noexcept).
/// @satisfies COMP-003-06
[[nodiscard]] float readKvElemOracle(const KvOracleView& view, std::size_t pos, std::size_t kvh, std::size_t d) noexcept
{
    const std::byte* headPtr = view.cache + pos * view.rowBytes + kvh * view.headBytes;
    switch (view.kvType) {
    case KvCacheType::F32: {
        float v = 0.0F;
        std::memcpy(&v, headPtr + d * 4, 4);
        return v;
    }
    case KvCacheType::F16: {
        std::uint16_t h = 0;
        std::memcpy(&h, headPtr + d * 2, 2);
        return gguf::fp16ToFloat32(h);
    }
    case KvCacheType::Q8_0: {
        const std::byte* bp = headPtr + (d >> 5U) * 34U;
        std::uint16_t dh    = 0;
        std::int8_t qv      = 0;
        std::memcpy(&dh, bp, 2);
        std::memcpy(&qv, bp + 2 + (d & 31U), 1);
        return gguf::fp16ToFloat32(dh) * static_cast<float>(qv);
    }
    case KvCacheType::Q4_0: {
        const std::size_t lane = d & 31U;
        const std::byte* bp    = headPtr + (d >> 5U) * 18U;
        std::uint16_t dh       = 0;
        std::memcpy(&dh, bp, 2);
        const std::uint8_t packed = static_cast<std::uint8_t>(bp[2 + (lane & 15U)]);
        const int nib             = (lane < 16U) ? static_cast<int>(packed & 0x0FU)
                                                 : static_cast<int>(static_cast<unsigned int>(packed) >> 4U);
        return gguf::fp16ToFloat32(dh) * static_cast<float>(nib - 8);
    }
    default:
        return 0.0F;
    }
}

/// @brief Computes sparse GQA attention for one query head over `count` selected positions.
/// @param[out] oPtr Output head slice (`headDim` floats).
/// @param[in] qhPtr Query head slice (`headDim` floats).
/// @param[in] kvViews Pair of `[kView, vView]` packed KV cache views.
/// @param[in] tokIdx Selected token index array (`count` entries).
/// @param[in] params Sparse GQA parameters and KV head index encoded in `batch`.
/// @throws None (noexcept).
/// @satisfies COMP-003-06
void runSparseGqaHead(float* oPtr, const float* qhPtr, const KvOracleView* kvViews, const std::uint32_t* tokIdx,
    const GqaAttentionBatchSparseParams& params) noexcept
{
    const std::size_t count = params.maxSelected;
    const std::size_t kvh   = params.batch;
    std::vector<float> scores(count, 0.0F);
    float maxScore = -std::numeric_limits<float>::infinity();
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t pos = tokIdx[i];
        float dot             = 0.0F;
        for (std::size_t d = 0; d < params.headDim; ++d) {
            dot += qhPtr[d] * readKvElemOracle(kvViews[0], pos, kvh, d);
        }
        const float s = dot * params.scale;
        scores[i]     = s;
        if (s > maxScore) {
            maxScore = s;
        }
    }
    float sumExp = 0.0F;
    for (std::size_t i = 0; i < count; ++i) {
        scores[i] = std::exp(scores[i] - maxScore);
        sumExp += scores[i];
    }
    const float inv = (sumExp > 0.0F) ? (1.0F / sumExp) : 0.0F;
    std::fill(oPtr, oPtr + params.headDim, 0.0F);
    for (std::size_t i = 0; i < count; ++i) {
        const float w         = scores[i] * inv;
        const std::size_t pos = tokIdx[i];
        for (std::size_t d = 0; d < params.headDim; ++d) {
            oPtr[d] += w * readKvElemOracle(kvViews[1], pos, kvh, d);
        }
    }
}

/// @brief Executes sparse GQA for one batch token across all query heads.
/// @param[out] outTok Output token float pointer (`numQHeads * headDim`).
/// @param[in] qTok Query token float pointer (`numQHeads * headDim`).
/// @param[in] kvViews Pair of `[kView, vView]` packed KV cache views.
/// @param[in] tokIdx Selected token index array (`count` entries).
/// @param[in] params Sparse GQA parameters (`maxSelected` holds `count`).
/// @throws None (noexcept).
/// @satisfies COMP-003-09
void runSparseGqaToken(float* outTok, const float* qTok, const KvOracleView* kvViews, const std::uint32_t* tokIdx,
    const GqaAttentionBatchSparseParams& params) noexcept
{
    const std::size_t groupSize = params.numQHeads / params.numKVHeads;
    for (std::size_t qh = 0; qh < params.numQHeads; ++qh) {
        GqaAttentionBatchSparseParams hp = params;
        hp.batch                         = qh / groupSize;
        runSparseGqaHead(outTok + qh * params.headDim, qTok + qh * params.headDim, kvViews, tokIdx, hp);
    }
}

/// @brief Dispatches batched dense FP32 GQA attention to the active CPU kernel tier.
/// @param[in] tier Active CPU kernel tier.
/// @param[in] pool Optional thread pool pointer for SIMD tiers.
/// @param[in] args Batched GQA kernel arguments.
/// @satisfies COMP-003-09
void dispatchDenseGqaBatch(CpuKernelTier tier, x86_64::generic::ThreadPool* pool, const ::generic::GqaBatchArgs& args)
{
    const CpuKernelTier effective = ((args.headDim <= 512) && (pool != nullptr)) ? tier : CpuKernelTier::Generic;
    if (effective == CpuKernelTier::AmdZen3) {
        amd::zen3::gqaAttentionBatch(*pool, args);
    } else if (effective == CpuKernelTier::X8664Generic) {
        x86_64::generic::gqaAttentionBatch(*pool, args);
    } else {
        generic::gqaAttentionBatch(args);
    }
}

/// @brief Executes quantised batch grouped-query attention across threads when beneficial.
/// @param[in] pool Optional thread pool pointer.
/// @param[in] totalItems Number of `(token, head)` work items.
/// @param[in] ctx Quantised batch attention context.
/// @throws None (noexcept).
/// @satisfies COMP-003-09
void runGqaBatchQuant(x86_64::generic::ThreadPool* pool, std::size_t totalItems, const GqaBatchQuantCtx& ctx) noexcept
{
    if ((pool != nullptr) && (totalItems > 1)) {
        pool->parallelFor(totalItems, 2, &gqaBatchQuantWorker, &ctx);
    } else {
        gqaBatchQuantWorker(0, totalItems, &ctx);
    }
}

} // namespace

/// @brief Shared GQA shape validation and dispatch helpers.
namespace detail {

/// @brief Validates dense GQA head geometry and scale parameters.
/// @param[in] numQHeads Query head count.
/// @param[in] numKVHeads KV head count.
/// @param[in] headDim Head dimension.
/// @param[in] kvType Active KV cache storage format.
/// @param[in] scale Attention dot-product scale.
/// @return `std::nullopt` when valid, or an `ErrorCode`.
/// @throws None (noexcept).
/// @satisfies COMP-003-09
[[nodiscard]] std::optional<ErrorCode> validateGqaShape(
    std::size_t numQHeads, std::size_t numKVHeads, std::size_t headDim, KvCacheType kvType, float scale) noexcept
{
    if (detail::anyZero({ numQHeads, numKVHeads, headDim }) || ((numQHeads % numKVHeads) != 0)
        || !detail::isHeadDimAlignedForKv(kvType, headDim)) {
        return ErrorCode::InvalidShape;
    }
    if (!detail::isValidPositiveFloat(scale)) {
        return ErrorCode::InvalidParameter;
    }
    return std::nullopt;
}

/// @brief Dispatches dense FP32 GQA attention to the active CPU kernel tier.
/// @param[in] tier Active CPU kernel tier.
/// @param[in] pool Optional thread pool pointer for SIMD tiers.
/// @param[in] args GQA kernel arguments.
/// @satisfies COMP-003-09
void dispatchDenseGqa(CpuKernelTier tier, x86_64::generic::ThreadPool* pool, const ::generic::GqaArgs& args)
{
    const CpuKernelTier effective = ((args.headDim <= 512) && (pool != nullptr)) ? tier : CpuKernelTier::Generic;
    if (effective == CpuKernelTier::AmdZen3) {
        amd::zen3::gqaAttention(*pool, args);
    } else if (effective == CpuKernelTier::X8664Generic) {
        x86_64::generic::gqaAttention(*pool, args);
    } else {
        generic::gqaAttention(args);
    }
}

} // namespace detail

std::expected<void, ErrorCode> CpuBackend::gqaAttentionBatch(const GqaAttentionBatchParams& params)
{
    if (params.batch == 0) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    if (const std::optional<ErrorCode> shapeErr
        = detail::validateGqaShape(params.numQHeads, params.numKVHeads, params.headDim, params.kvType, params.scale)) {
        return std::unexpected(*shapeErr);
    }
    if (params.batch > std::numeric_limits<std::size_t>::max() - params.posStart) {
        return std::unexpected(ErrorCode::OutOfBounds);
    }
    const std::optional<std::size_t> qBytes = detail::floatBytesMul3(params.batch, params.numQHeads, params.headDim);
    const std::optional<std::size_t> kvDim  = detail::checkedMul(params.numKVHeads, params.headDim);
    const std::size_t rowBytes              = kvDim ? kvCacheRowBytes(params.kvType, *kvDim) : 0;
    const std::size_t headBytes             = kvCacheRowBytes(params.kvType, params.headDim);
    const std::optional<std::size_t> cBytes
        = (rowBytes > 0) ? detail::checkedMul(params.posStart + params.batch, rowBytes) : std::nullopt;
    if (!detail::allPresent(qBytes, cBytes) || (headBytes == 0)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes outBuf     = requireMutable(params.out, *qBytes);
    const detail::ConstBufRes qBuf     = requireConst(params.q, *qBytes);
    const detail::ConstBufRes kBuf     = requireConst(params.kCache, *cBytes);
    const detail::ConstBufRes vBuf     = requireConst(params.vCache, *cBytes);
    const std::optional<ErrorCode> err = detail::firstError(outBuf, qBuf, kBuf, vBuf);
    if (err) {
        return std::unexpected(*err);
    }
    x86_64::generic::ThreadPool* pool = m_pool ? &m_pool->pool : nullptr;
    if ((params.kvType != KvCacheType::F32) || !params.causal) {
        const GqaBatchQuantCtx ctx { static_cast<float*>(static_cast<void*>((**outBuf).data())),
            static_cast<const float*>(static_cast<const void*>((**qBuf).data())), (**kBuf).data(), (**vBuf).data(),
            params.numQHeads, params.numQHeads / params.numKVHeads, params.headDim, rowBytes, headBytes,
            params.posStart, params.batch, params.scale, params.kvType, params.causal };
        runGqaBatchQuant(pool, params.batch * params.numQHeads, ctx);
        return {};
    }
    const ::generic::GqaBatchArgs args { **outBuf, **qBuf, **kBuf, **vBuf, params.numQHeads, params.numKVHeads,
        params.headDim, params.posStart, params.batch, params.scale };
    dispatchDenseGqaBatch(m_tier, pool, args);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::causalConv1dSiluBatchSnap(
    const CausalConv1dSiluBatchSnapParams& params) noexcept
{
    if ((params.convDim == 0) || (params.kernelSize < 2) || (params.batch < 2) || (params.batch > 8)
        || (params.snapBuffers.size() < params.batch - 1)) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    const std::size_t inStride               = (params.inputStride > 0U) ? params.inputStride : params.convDim;
    const std::optional<std::size_t> ioBytes = detail::floatBytesMul(params.batch, params.convDim);
    const std::optional<std::size_t> inBytes
        = detail::floatBytes((params.batch - 1U) * inStride + params.inputOffset + params.convDim);
    const std::optional<std::size_t> sBytes = detail::floatBytesMul(params.convDim, params.kernelSize - 1);
    const std::optional<std::size_t> wBytes = detail::floatBytesMul(params.convDim, params.kernelSize);
    if (!detail::allPresent(ioBytes, inBytes, sBytes, wBytes)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes outBuf     = requireMutable(params.out, *ioBytes);
    const detail::MutBufRes stateBuf   = requireMutable(params.convState, *sBytes);
    const detail::ConstBufRes inBuf    = requireConst(params.input, *inBytes);
    const detail::ConstBufRes wBuf     = requireConst(params.weights, *wBytes);
    const std::optional<ErrorCode> err = detail::firstError(outBuf, stateBuf, inBuf, wBuf);
    if (err) {
        return std::unexpected(*err);
    }
    std::array<std::vector<std::byte>*, 7> snaps {};
    for (std::size_t s = 0; s < params.batch - 1; ++s) {
        const detail::MutBufRes sn = requireMutable(params.snapBuffers[s], *sBytes);
        if (!sn) {
            return std::unexpected(sn.error());
        }
        snaps[s] = *sn;
    }
    generic::qwen::qwen35::causalConv1dSiluBatchSnap({ **outBuf, **stateBuf, snaps, **inBuf, **wBuf, params.convDim,
        params.kernelSize, params.batch, params.inputStride, params.inputOffset });
    return {};
}

std::expected<void, ErrorCode> CpuBackend::gatedDeltaNetBatchSnap(const GatedDeltaNetBatchSnapParams& params) noexcept
{
    if (detail::anyZero({ params.numHeads, params.headDim }) || (params.batch < 2) || (params.batch > 8)
        || (params.snapBuffers.size() < params.batch - 1)) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    const std::optional<std::size_t> vBytes = detail::floatBytesMul3(params.batch, params.numHeads, params.headDim);
    const std::optional<std::size_t> sBytes = detail::floatBytesMul3(params.numHeads, params.headDim, params.headDim);
    const std::optional<std::size_t> hBytes = detail::floatBytesMul(params.batch, params.numHeads);
    if (!detail::allPresent(vBytes, sBytes, hBytes)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes oB         = requireMutable(params.out, *vBytes);
    const detail::MutBufRes sB         = requireMutable(params.stateBuf, *sBytes);
    const detail::ConstBufRes qB       = requireConst(params.q, *vBytes);
    const detail::ConstBufRes kB       = requireConst(params.k, *vBytes);
    const detail::ConstBufRes vB       = requireConst(params.v, *vBytes);
    const detail::ConstBufRes dB       = requireConst(params.decay, *hBytes);
    const detail::ConstBufRes bB       = requireConst(params.beta, *hBytes);
    const std::optional<ErrorCode> err = detail::firstError(oB, sB, qB, kB, vB, dB, bB);
    if (err) {
        return std::unexpected(*err);
    }
    std::array<std::vector<std::byte>*, 7> snaps {};
    for (std::size_t s = 0; s < params.batch - 1; ++s) {
        const detail::MutBufRes sn = requireMutable(params.snapBuffers[s], *sBytes);
        if (!sn) {
            return std::unexpected(sn.error());
        }
        snaps[s] = *sn;
    }
    const ::generic::DeltaNetSnapArgs args { **oB, **sB, snaps, **qB, **kB, **vB, **dB, **bB, params.numHeads,
        params.headDim, params.batch };
    if (m_tier == CpuKernelTier::AmdZen3) {
        amd::zen3::qwen::qwen35::gatedDeltaNetBatchSnap(m_pool->pool, args);
    } else if (m_tier == CpuKernelTier::X8664Generic) {
        x86_64::generic::qwen::qwen35::gatedDeltaNetBatchSnap(m_pool->pool, args);
    } else {
        generic::qwen::qwen35::gatedDeltaNetBatchSnap(args);
    }
    return {};
}

std::expected<void, ErrorCode> CpuBackend::qsaAppendAndPoolKeys(const QsaAppendAndPoolKeysParams& params) noexcept
{
    if (!isValidQsaPoolParams(params)) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    const std::size_t numPoolsAfter = (params.posStart + params.batch) / params.compressRatio;
    const std::optional<std::size_t> poolBytes
        = detail::checkedMul(numPoolsAfter, params.idxDim).and_then([](std::size_t elems) {
              return detail::checkedMul(elems, sizeof(std::uint16_t));
          });
    const std::optional<std::size_t> ringBytes = detail::floatBytesMul(16, params.idxDim);
    const std::optional<std::size_t> kRawBytes = detail::floatBytesMul(params.batch, params.idxDim);
    const std::optional<std::size_t> normBytes = detail::floatBytes(params.idxDim);
    if (!detail::allPresent(poolBytes, ringBytes, kRawBytes, normBytes)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes pB         = requireMutable(params.idxKPoolCache, numPoolsAfter == 0 ? 0 : *poolBytes);
    const detail::MutBufRes rB         = requireMutable(params.idxKRawRing, *ringBytes);
    const detail::ConstBufRes kB       = requireConst(params.kRaw, *kRawBytes);
    const detail::ConstBufRes nB       = requireConst(params.kNorm, *normBytes);
    const std::optional<ErrorCode> err = detail::firstError(pB, rB, kB, nB);
    if (err) {
        return std::unexpected(*err);
    }
    runQsaPoolKeys(static_cast<std::uint16_t*>(static_cast<void*>((*pB)->data())),
        static_cast<float*>(static_cast<void*>((*rB)->data())),
        static_cast<const float*>(static_cast<const void*>((*kB)->data())),
        static_cast<const float*>(static_cast<const void*>((*nB)->data())), params);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::qsaScoreAndSelectTopK(const QsaScoreAndSelectTopKParams& params) noexcept
{
    if (detail::anyZero({ params.batch, params.idxHeads, params.idxDim, params.compressRatio })
        || (params.topK < params.compressRatio)) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    const std::size_t topPools    = params.topK / params.compressRatio;
    const std::size_t maxSelected = topPools * params.compressRatio + (params.compressRatio - 1);
    const std::size_t maxPools    = (params.posStart + params.batch) / params.compressRatio;
    const std::optional<std::size_t> idxBytes
        = detail::checkedMul(params.batch, maxSelected).and_then([](std::size_t elems) {
              return detail::checkedMul(elems, sizeof(std::uint32_t));
          });
    const std::optional<std::size_t> cntBytes = detail::checkedMul(params.batch, sizeof(std::uint32_t));
    const std::optional<std::size_t> qBytes   = detail::floatBytesMul3(params.batch, params.idxHeads, params.idxDim);
    const std::optional<std::size_t> poolBytes
        = detail::checkedMul(maxPools, params.idxDim).and_then([](std::size_t elems) {
              return detail::checkedMul(elems, sizeof(std::uint16_t));
          });
    if (!detail::allPresent(idxBytes, cntBytes, qBytes, poolBytes)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes outIB      = requireMutable(params.outSelectedIndices, *idxBytes);
    const detail::MutBufRes outCB      = requireMutable(params.outSelectedCounts, *cntBytes);
    const detail::ConstBufRes qB       = requireConst(params.idxQ, *qBytes);
    const detail::ConstBufRes pB       = requireConst(params.idxKPoolCache, maxPools == 0 ? 0 : *poolBytes);
    const std::optional<ErrorCode> err = detail::firstError(outIB, outCB, qB, pB);
    if (err) {
        return std::unexpected(*err);
    }
    auto* outIdx        = static_cast<std::uint32_t*>(static_cast<void*>((*outIB)->data()));
    auto* outCnt        = static_cast<std::uint32_t*>(static_cast<void*>((*outCB)->data()));
    const auto* qPtr    = static_cast<const float*>(static_cast<const void*>((*qB)->data()));
    const auto* poolPtr = static_cast<const std::uint16_t*>(static_cast<const void*>((*pB)->data()));
    for (std::size_t t = 0; t < params.batch; ++t) {
        outCnt[t] = scoreAndSelectQsaToken(outIdx + t * maxSelected, qPtr + t * params.idxHeads * params.idxDim,
            poolPtr, params.posStart + t + 1, params);
    }
    return {};
}

std::expected<void, ErrorCode> CpuBackend::gqaAttentionSparse(const GqaAttentionSparseParams& params)
{
    return gqaAttentionBatchSparse(
        { params.out, params.q, params.kCache, params.vCache, params.selectedIndices, params.selectedCount,
            params.maxSelected, params.numQHeads, params.numKVHeads, params.headDim, 1, params.scale, params.kvType });
}

namespace {

/// @brief Validates one batch token's sparse KV selection count and index bounds.
/// @param[in] tokIdx Pointer to the token's selected KV indices.
/// @param[in] count Number of active indices for the token.
/// @param[in] maxSelected Configured maximum indices per token.
/// @param[in] maxValidPos Exclusive upper bound of valid KV cache positions.
/// @return `std::nullopt` when valid, or an `ErrorCode` describing the failure.
/// @throws None (noexcept).
/// @satisfies COMP-003-09
[[nodiscard]] std::optional<ErrorCode> validateSparseTokenIndices(
    const std::uint32_t* tokIdx, std::size_t count, std::size_t maxSelected, std::size_t maxValidPos) noexcept
{
    if ((count == 0) || (count > maxSelected)) {
        return ErrorCode::InvalidShape;
    }
    for (std::size_t i = 0; i < count; ++i) {
        if (tokIdx[i] >= maxValidPos) {
            return ErrorCode::OutOfBounds;
        }
    }
    return std::nullopt;
}

} // namespace

std::expected<void, ErrorCode> CpuBackend::gqaAttentionBatchSparse(const GqaAttentionBatchSparseParams& params)
{
    if (detail::anyZero({ params.batch, params.numQHeads, params.numKVHeads, params.headDim, params.maxSelected })
        || ((params.numQHeads % params.numKVHeads) != 0) || !std::isfinite(params.scale)) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    const std::size_t rowBytes              = kvCacheRowBytes(params.kvType, params.numKVHeads * params.headDim);
    const std::size_t headBytes             = kvCacheRowBytes(params.kvType, params.headDim);
    const std::optional<std::size_t> qBytes = detail::floatBytesMul3(params.batch, params.numQHeads, params.headDim);
    const std::optional<std::size_t> iBytes
        = detail::checkedMul(params.batch, params.maxSelected).and_then([](std::size_t elems) {
              return detail::checkedMul(elems, sizeof(std::uint32_t));
          });
    const std::optional<std::size_t> cBytes = detail::checkedMul(params.batch, sizeof(std::uint32_t));
    if (!detail::allPresent(qBytes, iBytes, cBytes) || (rowBytes == 0)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes oB         = requireMutable(params.out, *qBytes);
    const detail::ConstBufRes qB       = requireConst(params.q, *qBytes);
    const detail::ConstBufRes kB       = requireConst(params.kCache, rowBytes);
    const detail::ConstBufRes vB       = requireConst(params.vCache, rowBytes);
    const detail::ConstBufRes iB       = requireConst(params.selectedIndices, *iBytes);
    const detail::ConstBufRes cB       = requireConst(params.selectedCounts, *cBytes);
    const std::optional<ErrorCode> err = detail::firstError(oB, qB, kB, vB, iB, cB);
    if (err) {
        return std::unexpected(*err);
    }
    const KvOracleView kvViews[2] { { (*kB)->data(), rowBytes, headBytes, params.kvType },
        { (*vB)->data(), rowBytes, headBytes, params.kvType } };
    const std::size_t maxValidPos = std::min((*kB)->size() / rowBytes, (*vB)->size() / rowBytes);
    const auto* idxPtr            = static_cast<const std::uint32_t*>(static_cast<const void*>((*iB)->data()));
    const auto* cntPtr            = static_cast<const std::uint32_t*>(static_cast<const void*>((*cB)->data()));
    for (std::size_t b = 0; b < params.batch; ++b) {
        const std::size_t count     = cntPtr[b];
        const std::uint32_t* tokIdx = idxPtr + b * params.maxSelected;
        if (const std::optional<ErrorCode> idxErr
            = validateSparseTokenIndices(tokIdx, count, params.maxSelected, maxValidPos);
            idxErr) {
            return std::unexpected(*idxErr);
        }
        GqaAttentionBatchSparseParams tp = params;
        tp.maxSelected                   = count;
        runSparseGqaToken(
            static_cast<float*>(static_cast<void*>((*oB)->data())) + b * params.numQHeads * params.headDim,
            static_cast<const float*>(static_cast<const void*>((*qB)->data())) + b * params.numQHeads * params.headDim,
            kvViews, tokIdx, tp);
    }
    return {};
}

} // namespace compute
