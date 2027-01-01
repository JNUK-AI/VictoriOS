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

namespace compute {

namespace {

/// @brief Context for multi-threaded single-token quantized GQA attention.
/// @satisfies COMP-003-05
struct GqaQuantCtx {
    float* outPtr; ///< Output float pointer.
    const float* qPtr; ///< Query float pointer.
    const std::byte* kPtr; ///< Key cache byte pointer.
    const std::byte* vPtr; ///< Value cache byte pointer.
    std::size_t groupSize; ///< Query heads per KV head.
    std::size_t headDim; ///< Head dimension.
    std::size_t rowBytes; ///< Bytes per cache row.
    std::size_t headBytes; ///< Bytes per cache head.
    std::size_t seqLen; ///< Active sequence length.
    float scale; ///< Score scale factor.
    KvCacheType kvType; ///< KV cache format.
};

/// @brief Worker callback for single-token quantized GQA over `[begin, end)` heads.
/// @param[in] begin First query head index.
/// @param[in] end One-past-last query head index.
/// @param[in] raw Opaque pointer to `GqaQuantCtx`.
/// @throws None (noexcept).
/// @satisfies COMP-003-05
void gqaQuantWorker(std::size_t begin, std::size_t end, const void* raw) noexcept
{
    const GqaQuantCtx* c = static_cast<const GqaQuantCtx*>(raw);
    std::vector<float> scratch(c->headDim * 2);
    for (std::size_t h = begin; h < end; ++h) {
        detail::runGqaHeadQuant({ c->outPtr + h * c->headDim, c->qPtr + h * c->headDim, c->kPtr, c->vPtr,
            h / c->groupSize, c->headDim, c->rowBytes, c->headBytes, c->seqLen, c->scale, c->kvType, scratch.data() });
    }
}

} // namespace

std::expected<void, ErrorCode> CpuBackend::gatedDeltaNetStep(const GatedDeltaNetStepParams& params) noexcept
{
    if (detail::anyZero({ params.numHeads, params.headDim })) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    const std::optional<std::size_t> vBytes = detail::floatBytesMul(params.numHeads, params.headDim);
    const std::optional<std::size_t> sBytes = detail::floatBytesMul3(params.numHeads, params.headDim, params.headDim);
    const std::optional<std::size_t> hBytes = detail::floatBytes(params.numHeads);
    if (!detail::allPresent(vBytes, sBytes, hBytes)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes outBuf     = requireMutable(params.out, *vBytes);
    const detail::MutBufRes stBuf      = requireMutable(params.stateBuf, *sBytes);
    const detail::ConstBufRes qBuf     = requireConst(params.q, *vBytes);
    const detail::ConstBufRes kBuf     = requireConst(params.k, *vBytes);
    const detail::ConstBufRes vBuf     = requireConst(params.v, *vBytes);
    const detail::ConstBufRes dBuf     = requireConst(params.decay, *hBytes);
    const detail::ConstBufRes bBuf     = requireConst(params.beta, *hBytes);
    const std::optional<ErrorCode> err = detail::firstError(outBuf, stBuf, qBuf, kBuf, vBuf, dBuf, bBuf);
    if (err) {
        return std::unexpected(*err);
    }
    const ::generic::DeltaNetStepArgs args { **outBuf, **stBuf, **qBuf, **kBuf, **vBuf, **dBuf, **bBuf, params.numHeads,
        params.headDim };
    switch (m_tier) {
    case CpuKernelTier::AmdZen3:
        amd::zen3::qwen::qwen35::gatedDeltaNetStep(m_pool->pool, args);
        break;
    case CpuKernelTier::X8664Generic:
        x86_64::generic::qwen::qwen35::gatedDeltaNetStep(m_pool->pool, args);
        break;
    case CpuKernelTier::Generic:
        generic::qwen::qwen35::gatedDeltaNetStep(args);
        break;
    default:
        break;
    }
    return {};
}

std::expected<void, ErrorCode> CpuBackend::gqaAttention(const GqaAttentionParams& params)
{
    if (params.seqLen == 0) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    if (const std::optional<ErrorCode> shapeErr
        = detail::validateGqaShape(params.numQHeads, params.numKVHeads, params.headDim, params.kvType, params.scale)) {
        return std::unexpected(*shapeErr);
    }
    const std::optional<std::size_t> qBytes = detail::floatBytesMul(params.numQHeads, params.headDim);
    const std::optional<std::size_t> kvDim  = detail::checkedMul(params.numKVHeads, params.headDim);
    const std::size_t rowBytes              = kvDim ? kvCacheRowBytes(params.kvType, *kvDim) : 0;
    const std::size_t headBytes             = kvCacheRowBytes(params.kvType, params.headDim);
    const std::optional<std::size_t> cBytes
        = (rowBytes > 0) ? detail::checkedMul(params.seqLen, rowBytes) : std::nullopt;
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
    if (params.kvType != KvCacheType::F32) {
        const GqaQuantCtx ctx { static_cast<float*>(static_cast<void*>((**outBuf).data())),
            static_cast<const float*>(static_cast<const void*>((**qBuf).data())), (**kBuf).data(), (**vBuf).data(),
            params.numQHeads / params.numKVHeads, params.headDim, rowBytes, headBytes, params.seqLen, params.scale,
            params.kvType };
        if ((m_pool != nullptr) && (params.numQHeads > 1)) {
            m_pool->pool.parallelFor(params.numQHeads, 2, &gqaQuantWorker, &ctx);
        } else {
            gqaQuantWorker(0, params.numQHeads, &ctx);
        }
        return {};
    }
    const ::generic::GqaArgs args { **outBuf, **qBuf, **kBuf, **vBuf, params.numQHeads, params.numKVHeads,
        params.headDim, params.seqLen, params.scale };
    detail::dispatchDenseGqa(m_tier, m_pool ? &m_pool->pool : nullptr, args);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::kvCacheAppend(const KvCacheAppendParams& params) noexcept
{
    BufferId kCache      = params.kCache;
    BufferId vCache      = params.vCache;
    BufferId kVec        = params.kSrc;
    BufferId vVec        = params.vSrc;
    std::size_t position = params.position;
    std::size_t kvDim    = params.kvDim;
    KvCacheType kvType   = params.kvType;
    if (kvDim == 0)
        return std::unexpected(ErrorCode::InvalidShape);
    const std::size_t rowBytes = kvCacheRowBytes(kvType, kvDim);
    if (rowBytes == 0)
        return std::unexpected(ErrorCode::InvalidShape);
    const auto posPlusOne
        = position < std::numeric_limits<std::size_t>::max() ? std::optional<std::size_t>(position + 1) : std::nullopt;
    const std::optional<std::size_t> cBytes = posPlusOne ? detail::checkedMul(*posPlusOne, rowBytes) : std::nullopt;
    const std::optional<std::size_t> vBytes = detail::floatBytes(kvDim);
    if (!detail::allPresent(cBytes, vBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes kcBuf      = requireMutable(kCache, *cBytes);
    const detail::MutBufRes vcBuf      = requireMutable(vCache, *cBytes);
    const detail::ConstBufRes kvBuf    = requireConst(kVec, *vBytes);
    const detail::ConstBufRes vvBuf    = requireConst(vVec, *vBytes);
    const std::optional<ErrorCode> err = detail::firstError(kcBuf, vcBuf, kvBuf, vvBuf);
    if (err) {
        return std::unexpected(*err);
    }
    if (kvType == KvCacheType::F32) {
        generic::kvCacheAppend({ **kcBuf, **vcBuf, **kvBuf, **vvBuf, position, kvDim });
    } else {
        const std::size_t off = position * rowBytes;
        detail::encodeKvRow((**kcBuf).data() + off,
            static_cast<const float*>(static_cast<const void*>((**kvBuf).data())), kvDim, kvType);
        detail::encodeKvRow((**vcBuf).data() + off,
            static_cast<const float*>(static_cast<const void*>((**vvBuf).data())), kvDim, kvType);
    }
    return {};
}

std::expected<void, ErrorCode> CpuBackend::causalConv1dSilu(const CausalConv1dSiluParams& params) noexcept
{
    BufferId dst           = params.out;
    BufferId convState     = params.convState;
    BufferId input         = params.input;
    BufferId weights       = params.weights;
    std::size_t convDim    = params.convDim;
    std::size_t kernelSize = params.kernelSize;
    if ((convDim == 0) || (kernelSize < 2))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::optional<std::size_t> stateElems  = detail::checkedMul(convDim, kernelSize - 1);
    const std::optional<std::size_t> weightElems = detail::checkedMul(convDim, kernelSize);
    if (!detail::allPresent(stateElems, weightElems))
        return std::unexpected(ErrorCode::InvalidSize);
    const std::optional<std::size_t> dBytes = detail::floatBytes(convDim);
    const std::optional<std::size_t> sBytes = detail::floatBytes(*stateElems);
    const std::optional<std::size_t> wBytes = detail::floatBytes(*weightElems);
    if (!detail::allPresent(dBytes, sBytes, wBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dBuf       = requireMutable(dst, *dBytes);
    const detail::MutBufRes sBuf       = requireMutable(convState, *sBytes);
    const detail::ConstBufRes iBuf     = requireConst(input, *dBytes);
    const detail::ConstBufRes wBuf     = requireConst(weights, *wBytes);
    const std::optional<ErrorCode> err = detail::firstError(dBuf, sBuf, iBuf, wBuf);
    if (err) {
        return std::unexpected(*err);
    }
    generic::qwen::qwen35::causalConv1dSilu({ **dBuf, **sBuf, **iBuf, **wBuf, convDim, kernelSize });
    return {};
}

std::expected<void, ErrorCode> CpuBackend::deltaNetPrepare(const DeltaNetPrepareParams& params) noexcept
{
    if (detail::anyZero({ params.numKHeads, params.numVHeads, params.stateDim })
        || ((params.numVHeads % params.numKHeads) != 0)) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    if (!detail::isValidPositiveFloat(params.eps)) {
        return std::unexpected(ErrorCode::InvalidParameter);
    }
    if (params.alphaOffset > std::numeric_limits<std::size_t>::max() - params.numVHeads) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const std::optional<std::size_t> qkDim = detail::checkedMul(params.numKHeads, params.stateDim);
    const std::optional<std::size_t> vDim  = detail::checkedMul(params.numVHeads, params.stateDim);
    if (!detail::allPresent(qkDim, vDim) || (*qkDim > (std::numeric_limits<std::size_t>::max() - *vDim) / 2)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const std::optional<std::size_t> qkvBytes = detail::floatBytes(2 * *qkDim + *vDim);
    const std::optional<std::size_t> vBytes   = detail::floatBytes(*vDim);
    const std::optional<std::size_t> hBytes   = detail::floatBytes(params.numVHeads);
    const std::optional<std::size_t> aBytes   = detail::floatBytes(params.alphaOffset + params.numVHeads);
    if (!detail::allPresent(qkvBytes, vBytes, hBytes, aBytes)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes qB         = requireMutable(params.qOut, *vBytes);
    const detail::MutBufRes kB         = requireMutable(params.kOut, *vBytes);
    const detail::MutBufRes vB         = requireMutable(params.vOut, *vBytes);
    const detail::MutBufRes dB         = requireMutable(params.decayOut, *hBytes);
    const detail::MutBufRes bB         = requireMutable(params.betaOut, *hBytes);
    const detail::ConstBufRes cB       = requireConst(params.convQkv, *qkvBytes);
    const detail::ConstBufRes aB       = requireConst(params.alphaRaw, *aBytes);
    const detail::ConstBufRes brB      = requireConst(params.betaRaw, *hBytes);
    const detail::ConstBufRes dtB      = requireConst(params.dtBias, *hBytes);
    const detail::ConstBufRes saB      = requireConst(params.ssmA, *hBytes);
    const std::optional<ErrorCode> err = detail::firstError(qB, kB, vB, dB, bB, cB, aB, brB, dtB, saB);
    if (err) {
        return std::unexpected(*err);
    }
    generic::qwen::qwen35::deltaNetPrepare({ **qB, **kB, **vB, **dB, **bB, **cB, **aB, **brB, **dtB, **saB,
        params.numKHeads, params.numVHeads, params.stateDim, params.eps, params.alphaOffset });
    return {};
}

std::expected<void, ErrorCode> CpuBackend::gatedRmsNormSilu(const GatedRmsNormSiluParams& params) noexcept
{
    BufferId dst         = params.dst;
    BufferId src         = params.src;
    BufferId weight      = params.weight;
    BufferId gate        = params.gate;
    std::size_t numHeads = params.numHeads;
    std::size_t headDim  = params.headDim;
    float eps            = params.eps;
    if (detail::anyZero({ numHeads, headDim }))
        return std::unexpected(ErrorCode::InvalidShape);
    if (!(eps > 0.0F) || !std::isfinite(eps))
        return std::unexpected(ErrorCode::InvalidParameter);
    const std::optional<std::size_t> total = detail::checkedMul(numHeads, headDim);
    if (!total)
        return std::unexpected(ErrorCode::InvalidSize);
    const std::optional<std::size_t> bytes  = detail::floatBytes(*total);
    const std::optional<std::size_t> wBytes = detail::floatBytes(headDim);
    if (!detail::allPresent(bytes, wBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dBuf       = requireMutable(dst, *bytes);
    const detail::ConstBufRes sBuf     = requireConst(src, *bytes);
    const detail::ConstBufRes gBuf     = requireConst(gate, *bytes);
    const detail::ConstBufRes wBuf     = requireConst(weight, *wBytes);
    const std::optional<ErrorCode> err = detail::firstError(dBuf, sBuf, gBuf, wBuf);
    if (err) {
        return std::unexpected(*err);
    }
    generic::qwen::qwen35::gatedRmsNormSilu({ **dBuf, **sBuf, **wBuf, **gBuf, numHeads, headDim, eps });
    return {};
}

std::expected<void, ErrorCode> CpuBackend::kvCacheAppendBatch(const KvCacheAppendBatchParams& params) noexcept
{
    BufferId kCache      = params.kCache;
    BufferId vCache      = params.vCache;
    BufferId kVec        = params.kSrc;
    BufferId vVec        = params.vSrc;
    std::size_t posStart = params.posStart;
    std::size_t kvDim    = params.kvDim;
    std::size_t batch    = params.batch;
    KvCacheType kvType   = params.kvType;
    if (detail::anyZero({ kvDim, batch }))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::size_t rowBytes = kvCacheRowBytes(kvType, kvDim);
    if (rowBytes == 0)
        return std::unexpected(ErrorCode::InvalidShape);
    if (batch > std::numeric_limits<std::size_t>::max() - posStart)
        return std::unexpected(ErrorCode::OutOfBounds);
    const std::optional<std::size_t> vecElems = detail::checkedMul(batch, kvDim);
    const std::optional<std::size_t> cBytes   = detail::checkedMul(posStart + batch, rowBytes);
    const std::optional<std::size_t> vBytes   = vecElems ? detail::floatBytes(*vecElems) : std::nullopt;
    if (!detail::allPresent(cBytes, vBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes kcBuf      = requireMutable(kCache, *cBytes);
    const detail::MutBufRes vcBuf      = requireMutable(vCache, *cBytes);
    const detail::ConstBufRes kvBuf    = requireConst(kVec, *vBytes);
    const detail::ConstBufRes vvBuf    = requireConst(vVec, *vBytes);
    const std::optional<ErrorCode> err = detail::firstError(kcBuf, vcBuf, kvBuf, vvBuf);
    if (err) {
        return std::unexpected(*err);
    }
    if (kvType == KvCacheType::F32) {
        generic::kvCacheAppendBatch({ **kcBuf, **vcBuf, **kvBuf, **vvBuf, posStart, kvDim, batch });
    } else {
        const auto* kSrc = static_cast<const float*>(static_cast<const void*>((**kvBuf).data()));
        const auto* vSrc = static_cast<const float*>(static_cast<const void*>((**vvBuf).data()));
        for (std::size_t b = 0; b < batch; ++b) {
            const std::size_t off = (posStart + b) * rowBytes;
            detail::encodeKvRow((**kcBuf).data() + off, kSrc + b * kvDim, kvDim, kvType);
            detail::encodeKvRow((**vcBuf).data() + off, vSrc + b * kvDim, kvDim, kvType);
        }
    }
    return {};
}

std::expected<void, ErrorCode> CpuBackend::causalConv1dSiluBatch(const CausalConv1dSiluBatchParams& params) noexcept
{
    BufferId dst           = params.out;
    BufferId convState     = params.convState;
    BufferId input         = params.input;
    BufferId weights       = params.weights;
    std::size_t convDim    = params.convDim;
    std::size_t kernelSize = params.kernelSize;
    std::size_t batch      = params.batch;
    if ((convDim == 0) || (kernelSize < 2) || (batch == 0))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::size_t inStride                   = (params.inputStride > 0U) ? params.inputStride : convDim;
    const std::optional<std::size_t> inElems     = detail::checkedMul(batch - 1U, inStride);
    const std::optional<std::size_t> ioElems     = detail::checkedMul(batch, convDim);
    const std::optional<std::size_t> stateElems  = detail::checkedMul(convDim, kernelSize - 1);
    const std::optional<std::size_t> weightElems = detail::checkedMul(convDim, kernelSize);
    const std::optional<std::size_t> ioBytes     = ioElems ? detail::floatBytes(*ioElems) : std::nullopt;
    const std::optional<std::size_t> inBytes
        = inElems ? detail::floatBytes(*inElems + params.inputOffset + convDim) : std::nullopt;
    const std::optional<std::size_t> sBytes = stateElems ? detail::floatBytes(*stateElems) : std::nullopt;
    const std::optional<std::size_t> wBytes = weightElems ? detail::floatBytes(*weightElems) : std::nullopt;
    if (!detail::allPresent(ioBytes, inBytes, sBytes, wBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dBuf       = requireMutable(dst, *ioBytes);
    const detail::MutBufRes sBuf       = requireMutable(convState, *sBytes);
    const detail::ConstBufRes iBuf     = requireConst(input, *inBytes);
    const detail::ConstBufRes wBuf     = requireConst(weights, *wBytes);
    const std::optional<ErrorCode> err = detail::firstError(dBuf, sBuf, iBuf, wBuf);
    if (err) {
        return std::unexpected(*err);
    }
    generic::qwen::qwen35::causalConv1dSiluBatch(
        { **dBuf, **sBuf, **iBuf, **wBuf, convDim, kernelSize, batch, params.inputStride, params.inputOffset });
    return {};
}

std::expected<void, ErrorCode> CpuBackend::deltaNetPrepareBatch(const DeltaNetPrepareBatchParams& params) noexcept
{
    if (detail::anyZero({ params.numKHeads, params.numVHeads, params.stateDim, params.batch })
        || ((params.numVHeads % params.numKHeads) != 0)) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    if (!detail::isValidPositiveFloat(params.eps)) {
        return std::unexpected(ErrorCode::InvalidParameter);
    }
    const std::optional<std::size_t> qkDim = detail::checkedMul(params.numKHeads, params.stateDim);
    const std::optional<std::size_t> vDim  = detail::checkedMul(params.numVHeads, params.stateDim);
    if (!detail::allPresent(qkDim, vDim) || (*qkDim > (std::numeric_limits<std::size_t>::max() - *vDim) / 2)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const std::size_t baStride              = (params.betaAlphaStride > 0U) ? params.betaAlphaStride : params.numVHeads;
    const std::optional<std::size_t> cBytes = detail::floatBytesMul(params.batch, 2 * *qkDim + *vDim);
    const std::optional<std::size_t> vBytes = detail::floatBytesMul(params.batch, *vDim);
    const std::optional<std::size_t> hBytes = detail::floatBytesMul(params.batch, params.numVHeads);
    const std::optional<std::size_t> aBytes
        = detail::floatBytes((params.batch - 1U) * baStride + params.alphaOffset + params.numVHeads);
    const std::optional<std::size_t> brBytes
        = detail::floatBytes((params.batch - 1U) * baStride + params.betaOffset + params.numVHeads);
    const std::optional<std::size_t> pBytes = detail::floatBytes(params.numVHeads);
    if (!detail::allPresent(cBytes, vBytes, hBytes, aBytes, brBytes, pBytes)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes qB         = requireMutable(params.qOut, *vBytes);
    const detail::MutBufRes kB         = requireMutable(params.kOut, *vBytes);
    const detail::MutBufRes vB         = requireMutable(params.vOut, *vBytes);
    const detail::MutBufRes dB         = requireMutable(params.decayOut, *hBytes);
    const detail::MutBufRes bB         = requireMutable(params.betaOut, *hBytes);
    const detail::ConstBufRes cB       = requireConst(params.convQkv, *cBytes);
    const detail::ConstBufRes aB       = requireConst(params.alphaRaw, *aBytes);
    const detail::ConstBufRes brB      = requireConst(params.betaRaw, *brBytes);
    const detail::ConstBufRes dtB      = requireConst(params.dtBias, *pBytes);
    const detail::ConstBufRes saB      = requireConst(params.ssmA, *pBytes);
    const std::optional<ErrorCode> err = detail::firstError(qB, kB, vB, dB, bB, cB, aB, brB, dtB, saB);
    if (err) {
        return std::unexpected(*err);
    }
    generic::qwen::qwen35::deltaNetPrepareBatch(
        { **qB, **kB, **vB, **dB, **bB, **cB, **aB, **brB, **dtB, **saB, params.numKHeads, params.numVHeads,
            params.stateDim, params.eps, params.batch, params.betaAlphaStride, params.alphaOffset, params.betaOffset });
    return {};
}

std::expected<void, ErrorCode> CpuBackend::gatedDeltaNetBatch(const GatedDeltaNetBatchParams& params) noexcept
{
    if (detail::anyZero({ params.numHeads, params.headDim, params.batch })) {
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
    const ::generic::DeltaNetBatchArgs args { **oB, **sB, **qB, **kB, **vB, **dB, **bB, params.numHeads, params.headDim,
        params.batch };
    switch (m_tier) {
    case CpuKernelTier::AmdZen3:
        amd::zen3::qwen::qwen35::gatedDeltaNetBatch(m_pool->pool, args);
        break;
    case CpuKernelTier::X8664Generic:
        x86_64::generic::qwen::qwen35::gatedDeltaNetBatch(m_pool->pool, args);
        break;
    case CpuKernelTier::Generic:
        generic::qwen::qwen35::gatedDeltaNetBatch(args);
        break;
    default:
        break;
    }
    return {};
}

namespace {

/// @brief Reports whether any mutable buffer aliases another buffer in `PackedCausalAttnParams`.
/// @param[in] p Packed causal attention parameters to inspect.
/// @return `true` when mutable outputs overlap each other or any read-only input.
/// @throws None (noexcept).
/// @satisfies COMP-003-05
[[nodiscard]] bool hasPackedAttnAlias(const PackedCausalAttnParams& p) noexcept
{
    const BufferId muts[3] { p.out, p.q, p.k };
    const BufferId reads[3] { p.v, p.qNormWeight, p.kNormWeight };
    if ((p.out == p.q) || (p.out == p.k) || (p.q == p.k) || (p.k == p.v)) {
        return true;
    }
    for (const BufferId m : muts) {
        for (const BufferId r : reads) {
            if (m == r) {
                return true;
            }
        }
    }
    return false;
}

/// @brief Sums span lengths after verifying contiguous non-empty non-overflowing ranges.
/// @param[in] spans Sequence span descriptors.
/// @return Total token count across `spans`, or `ErrorCode::InvalidShape`.
/// @throws None (noexcept).
/// @satisfies COMP-003-05
[[nodiscard]] std::expected<std::size_t, ErrorCode> sumPackedSpanTokens(std::span<const PackedSpan> spans) noexcept
{
    std::size_t totalTokens = 0U;
    for (const PackedSpan& sp : spans) {
        if ((sp.length == 0U) || (sp.start != totalTokens)
            || (sp.length > std::numeric_limits<std::size_t>::max() - totalTokens)) {
            return std::unexpected(ErrorCode::InvalidShape);
        }
        totalTokens += sp.length;
    }
    return totalTokens;
}

/// @brief Validates packed causal attention shape, buffer aliasing, and span totals.
/// @param[in] params Packed causal attention parameters.
/// @return Total token count across `params.spans`, or validation `ErrorCode`.
/// @throws None (noexcept).
/// @satisfies COMP-003-05
[[nodiscard]] std::expected<std::size_t, ErrorCode> validatePackedAttnSpans(
    const PackedCausalAttnParams& params) noexcept
{
    if (params.spans.empty() || detail::anyZero({ params.numQHeads, params.numKVHeads, params.headDim })
        || ((params.numQHeads % params.numKVHeads) != 0U) || ((params.headDim % 2U) != 0U)
        || !detail::isValidPositiveFloat(params.ropeFreqBase) || !detail::isValidPositiveFloat(params.rmsEps)) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    if (hasPackedAttnAlias(params)) {
        return std::unexpected(ErrorCode::InvalidParameter);
    }
    if (params.headDim > 512U) {
        return std::unexpected(ErrorCode::NotSupported);
    }
    return sumPackedSpanTokens(params.spans);
}

} // namespace

std::expected<void, ErrorCode> CpuBackend::packedCausalAttention(const PackedCausalAttnParams& params) noexcept
{
    const std::expected<std::size_t, ErrorCode> totalTokens = validatePackedAttnSpans(params);
    if (!totalTokens) {
        return std::unexpected(totalTokens.error());
    }
    if (m_tier != CpuKernelTier::AmdZen3) {
        return std::unexpected(ErrorCode::NotSupported);
    }
    const std::optional<std::size_t> qBytes  = detail::floatBytesMul3(*totalTokens, params.numQHeads, params.headDim);
    const std::optional<std::size_t> kvBytes = detail::floatBytesMul3(*totalTokens, params.numKVHeads, params.headDim);
    const std::optional<std::size_t> wBytes  = detail::floatBytes(params.headDim);
    if (!detail::allPresent(qBytes, kvBytes, wBytes)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes outB       = requireMutable(params.out, *qBytes);
    const detail::MutBufRes qB         = requireMutable(params.q, *qBytes);
    const detail::MutBufRes kB         = requireMutable(params.k, *kvBytes);
    const detail::ConstBufRes vB       = requireConst(params.v, *kvBytes);
    const detail::ConstBufRes qwB      = requireConst(params.qNormWeight, *wBytes);
    const detail::ConstBufRes kwB      = requireConst(params.kNormWeight, *wBytes);
    const std::optional<ErrorCode> err = detail::firstError(outB, qB, kB, vB, qwB, kwB);
    if (err) {
        return std::unexpected(*err);
    }
    amd::zen3::PackedCausalAttnBuffers bufs { **outB, **qB, **kB, **vB, **qwB, **kwB };
    return amd::zen3::packedCausalAttention(m_pool->pool, bufs, params, *totalTokens);
}

} // namespace compute
