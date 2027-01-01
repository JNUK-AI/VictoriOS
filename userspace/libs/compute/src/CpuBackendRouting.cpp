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

/// @brief Validates `hcUpCombine` bounds and optionally activates `lo` in-place (`COMP-001-08`).
/// @param[in,out] loOrNull Optional `[batch, loStride]` bottleneck buffer mutated when non-null.
/// @param[in] params Hyper-connection dimensions, stride, and in-place flag.
/// @return Error code on invalid shape or overflow, otherwise `std::nullopt`.
/// @throws None (noexcept).
/// @satisfies COMP-001-08
[[nodiscard]] std::optional<ErrorCode> validateAndActivateHcLo(
    float* loOrNull, const HcUpCombineParams& params) noexcept
{
    if (detail::anyZero({ params.hcCount, params.hiddenDim, params.loDim, params.batch })
        || (params.loStride < params.loDim)) {
        return ErrorCode::InvalidShape;
    }
    if (!params.activateLoInPlace) {
        return std::nullopt;
    }
    if (params.loDim > (std::numeric_limits<std::size_t>::max() - params.hcCount)) {
        return ErrorCode::InvalidSize;
    }
    if (params.loStride < (params.loDim + params.hcCount)) {
        return ErrorCode::InvalidShape;
    }
    if (loOrNull == nullptr) {
        return std::nullopt;
    }
    const float invHc       = 1.0F / static_cast<float>(params.hcCount);
    const std::size_t width = params.loDim + params.hcCount;
    for (std::size_t t = 0U; t < params.batch; ++t) {
        const std::size_t base = t * params.loStride;
        for (std::size_t j = 0U; j < width; ++j) {
            const float v      = loOrNull[base + j] * invHc;
            loOrNull[base + j] = (j < params.loDim) ? (v / (1.0F + std::exp(-v))) : v;
        }
    }
    return std::nullopt;
}

/// @brief Applies repetition and presence penalties to logits for seen token IDs.
/// @param[in,out] lBuf Mutable logits byte buffer.
/// @param[in] sBuf Const seen token ID byte buffer.
/// @param[in] params Penalty scalars and range parameters.
/// @throws None (noexcept).
/// @satisfies COMP-001-08
void runApplyTokenPenalties(
    std::vector<std::byte>& lBuf, const std::vector<std::byte>& sBuf, const ApplyTokenPenaltiesParams& params) noexcept
{
    const bool applyRep = std::abs(params.repetitionPenalty - 1.0F) > 1e-6F;
    if (!applyRep && (std::abs(params.presencePenalty) <= 0.0F)) {
        return;
    }
    for (std::size_t i = 0; i < params.seenCount; ++i) {
        const std::size_t tok = static_cast<std::size_t>(detail::readU32(sBuf, i));
        if (tok < params.tokenOffset) {
            continue;
        }
        const std::size_t localIdx = tok - params.tokenOffset;
        if (localIdx >= params.vocabCount) {
            continue;
        }
        float v = detail::readFloat(lBuf, localIdx);
        if (applyRep) {
            v = (v > 0.0F) ? (v / params.repetitionPenalty) : (v * params.repetitionPenalty);
        }
        if (std::abs(params.presencePenalty) > 0.0F) {
            v -= params.presencePenalty;
        }
        detail::writeFloat(lBuf, localIdx, v);
    }
}

/// @brief Candidate `(value, index)` pair for top-K selection.
/// @satisfies COMP-001-08
struct TopKCandidate {
    float val; ///< Candidate score.
    std::uint32_t id; ///< Candidate index.
};

/// @brief Returns `true` when `a` ranks strictly ahead of `b` (higher value, lower index on tie).
/// @param[in] a First candidate.
/// @param[in] b Second candidate.
/// @return Ordering predicate.
/// @throws None (noexcept).
/// @satisfies COMP-001-08
[[nodiscard]] bool isBetterCandidate(const TopKCandidate& a, const TopKCandidate& b) noexcept
{
    const bool an = std::isnan(a.val);
    const bool bn = std::isnan(b.val);
    if (an || bn) {
        return !an && bn;
    }
    if ((a.val > b.val) || (a.val < b.val)) {
        return a.val > b.val;
    }
    return a.id < b.id;
}

/// @brief Selects the top-K candidates from `xBuf` into `ovBuf` and `oiBuf`.
/// @param[out] ovBuf Destination top-K values buffer.
/// @param[out] oiBuf Destination top-K indices buffer.
/// @param[in] xBuf Source logits buffer.
/// @param[in] count Input element count.
/// @param[in] k Requested top-K count (`<= 256`).
/// @throws None (noexcept).
/// @satisfies COMP-001-08
void runTopKSelect(std::vector<std::byte>& ovBuf, std::vector<std::byte>& oiBuf, const std::vector<std::byte>& xBuf,
    std::size_t count, std::size_t k) noexcept
{
    std::array<TopKCandidate, 256> top {};
    std::size_t filled = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const TopKCandidate cand { .val = detail::readFloat(xBuf, i), .id = static_cast<std::uint32_t>(i) };
        if ((filled < k) || isBetterCandidate(cand, top[k - 1])) {
            std::size_t pos = (filled < k) ? filled++ : (k - 1);
            while ((pos > 0) && isBetterCandidate(cand, top[pos - 1])) {
                top[pos] = top[pos - 1];
                --pos;
            }
            top[pos] = cand;
        }
    }
    for (std::size_t i = 0; i < k; ++i) {
        detail::writeFloat(ovBuf, i, top[i].val);
        detail::writeU32(oiBuf, i, top[i].id);
    }
}

/// @brief Runs fused FP16 Hyper-Connections up-combine kernel.
/// @param[out] dstP Output float pointer.
/// @param[in] rhP Residual HC stream float pointer.
/// @param[in] wP FP16 up-weight pointer.
/// @param[in] loP Low-rank activation pointer.
/// @param[in] params Shape parameters.
/// @throws None (noexcept).
/// @satisfies COMP-001-08
void runHcUpCombine(
    float* dstP, const float* rhP, const std::uint16_t* wP, const float* loP, const HcUpCombineParams& params) noexcept
{
    const std::size_t hcElems = params.hcCount * params.hiddenDim;
    const float invHc         = 1.0F / static_cast<float>(params.hcCount);
    for (std::size_t t = 0; t < params.batch; ++t) {
        const float* loRow  = loP + t * params.loStride;
        const float* rhBase = rhP + t * hcElems;
        for (std::size_t d = 0; d < params.hiddenDim; ++d) {
            float sum = 0.0F;
            for (std::size_t s = 0; s < params.hcCount; ++s) {
                const std::uint16_t* wRow = wP + (s * params.hiddenDim + d) * params.loDim;
                float gate                = 0.0F;
                for (std::size_t j = 0; j < params.loDim; ++j) {
                    gate += gguf::fp16ToFloat32(wRow[j]) * loRow[j];
                }
                sum += (1.0F / (1.0F + std::exp(-gate))) * rhBase[s * params.hiddenDim + d];
            }
            dstP[t * params.hiddenDim + d] = sum * invHc;
        }
    }
}

/// @brief Pointer bundle for PLE normalised gating kernel.
/// @satisfies COMP-001-08
struct PleNormGatePtrs {
    float* dst; ///< Output gated buffer.
    const float* q; ///< Query buffer.
    const float* k; ///< Key buffer.
    const float* v; ///< Value buffer.
    const float* kn; ///< Key norm weights.
    const float* qn; ///< Query norm weights.
};

/// @brief Runs PLE normalised dot-product gating over all tokens and HC streams.
/// @param[in] p Pointer bundle.
/// @param[in] params Shape and epsilon parameters.
/// @throws None (noexcept).
/// @satisfies COMP-001-08
void runPleNormGate(const PleNormGatePtrs& p, const PleNormGateParams& params) noexcept
{
    const float scale = 1.0F / std::sqrt(static_cast<float>(params.hiddenDim));
    for (std::size_t t = 0; t < params.batch; ++t) {
        const float* vRow = p.v + t * params.hiddenDim;
        for (std::size_t s = 0; s < params.hcCount; ++s) {
            const std::size_t off  = (t * params.hcCount + s) * params.hiddenDim;
            const std::size_t gOff = s * params.hiddenDim;
            float kSum             = 0.0F;
            float qSum             = 0.0F;
            for (std::size_t d = 0; d < params.hiddenDim; ++d) {
                kSum += p.k[off + d] * p.k[off + d];
                qSum += p.q[off + d] * p.q[off + d];
            }
            const float kInv = 1.0F / std::sqrt(kSum / static_cast<float>(params.hiddenDim) + params.eps);
            const float qInv = 1.0F / std::sqrt(qSum / static_cast<float>(params.hiddenDim) + params.eps);
            float dot        = 0.0F;
            for (std::size_t d = 0; d < params.hiddenDim; ++d) {
                dot += (p.k[off + d] * kInv * p.kn[gOff + d]) * (p.q[off + d] * qInv * p.qn[gOff + d]);
            }
            dot *= scale;
            const float mag  = std::sqrt(std::max(std::abs(dot), 1e-6F));
            const float sgn  = (dot > 0.0F) ? 1.0F : ((dot < 0.0F) ? -1.0F : 0.0F);
            const float gate = 1.0F / (1.0F + std::exp(-(sgn * mag)));
            for (std::size_t d = 0; d < params.hiddenDim; ++d) {
                p.dst[off + d] = vRow[d] * gate;
            }
        }
    }
}

/// @brief Pointer bundle for PLE circular 1D convolution kernel.
/// @satisfies COMP-001-08
struct PleConvPtrs {
    float* res; ///< In-place residual output.
    const float* g; ///< Gated value input.
    const float* in; ///< Convolution input.
    float* ring; ///< Circular history ring buffer.
    const float* w; ///< Depthwise weights.
};

/// @brief Runs PLE circular 1D convolution with SiLU and residual add.
/// @param[in] p Pointer bundle.
/// @param[in] params Convolution dimensions and ring parameters.
/// @throws None (noexcept).
/// @satisfies COMP-001-08
void runPleCircularConv1dAdd(const PleConvPtrs& p, const PleCircularConv1dAddParams& params) noexcept
{
    for (std::size_t c = 0; c < params.hcDim; ++c) {
        const float* w = p.w + c * params.kernelSize;
        for (std::size_t t = 0; t < params.batch; ++t) {
            const std::size_t head = (params.ringHead + t) % params.historyLen;
            const float curIn      = p.in[t * params.hcDim + c];
            float acc              = w[params.kernelSize - 1] * curIn;
            for (std::size_t k = 0; k + 1 < params.kernelSize; ++k) {
                const std::size_t idx = (head + k * params.dilation) % params.historyLen;
                acc += w[k] * p.ring[idx * params.hcDim + c];
            }
            const float siluAcc = acc / (1.0F + std::exp(-acc));
            p.res[t * params.hcDim + c] += p.g[t * params.hcDim + c] + siluAcc;
            p.ring[head * params.hcDim + c] = curIn;
        }
    }
}

/// @brief Runs DFlash2 dynamic causal convolution over a token block.
/// @param[out] dstP Output float pointer.
/// @param[in] hP Hidden state float pointer.
} // namespace

std::expected<void, ErrorCode> CpuBackend::argmax(
    BufferId outVal, BufferId outIdx, BufferId x, std::size_t count) noexcept
{
    if (count == 0)
        return std::unexpected(ErrorCode::InvalidShape);
    const std::optional<std::size_t> bytes = detail::floatBytes(count);
    if (!bytes)
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes ovBuf      = requireMutable(outVal, sizeof(float));
    const detail::MutBufRes oiBuf      = requireMutable(outIdx, sizeof(std::uint32_t));
    const detail::ConstBufRes buf      = requireConst(x, *bytes);
    const std::optional<ErrorCode> err = detail::firstError(ovBuf, oiBuf, buf);
    if (err) {
        return std::unexpected(*err);
    }
    std::uint32_t idx = 0;
    switch (m_tier) {
    case CpuKernelTier::AmdZen3:
        idx = amd::zen3::argmax(m_pool->pool, **buf, count);
        break;
    case CpuKernelTier::X8664Generic:
        idx = x86_64::generic::argmax(m_pool->pool, **buf, count);
        break;
    case CpuKernelTier::Generic:
        idx = generic::argmax(**buf, count);
        break;
    default:
        break;
    }
    detail::writeFloat(**ovBuf, 0, detail::readFloat(**buf, idx));
    detail::writeU32(**oiBuf, 0, idx);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::filterLogitsAbove(const FilterLogitsAboveParams& params) noexcept
{
    BufferId outVals   = params.outVals;
    BufferId outIds    = params.outIds;
    BufferId outCount  = params.outCount;
    BufferId x         = params.x;
    BufferId maxValBuf = params.maxValBuf;
    std::size_t count  = params.count;
    float margin       = params.margin;
    std::size_t maxOut = params.maxOut;
    if (detail::anyZero({ count, maxOut }))
        return std::unexpected(ErrorCode::InvalidShape);
    if (!std::isfinite(margin) || (margin < 0.0F))
        return std::unexpected(ErrorCode::InvalidParameter);
    const std::optional<std::size_t> bytes     = detail::floatBytes(count);
    const std::optional<std::size_t> outVBytes = detail::floatBytes(maxOut);
    const std::optional<std::size_t> outIBytes = detail::checkedMul(maxOut, sizeof(std::uint32_t));
    if (!detail::allPresent(bytes, outVBytes, outIBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes ovBuf      = requireMutable(outVals, *outVBytes);
    const detail::MutBufRes oiBuf      = requireMutable(outIds, *outIBytes);
    const detail::MutBufRes ocBuf      = requireMutable(outCount, sizeof(std::uint32_t));
    const detail::ConstBufRes buf      = requireConst(x, *bytes);
    const detail::ConstBufRes mBuf     = requireConst(maxValBuf, sizeof(float));
    const std::optional<ErrorCode> err = detail::firstError(ovBuf, oiBuf, ocBuf, buf, mBuf);
    if (err) {
        return std::unexpected(*err);
    }
    const float threshold = detail::readFloat(**mBuf, 0) - margin;
    std::uint32_t written = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const float v = detail::readFloat(**buf, i);
        if (v >= threshold) {
            if (written < maxOut) {
                detail::writeFloat(**ovBuf, written, v);
                detail::writeU32(**oiBuf, written, static_cast<std::uint32_t>(i));
            }
            ++written;
        }
    }
    detail::writeU32(**ocBuf, 0, written);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::applyTokenPenalties(const ApplyTokenPenaltiesParams& params) noexcept
{
    if (params.vocabCount == 0) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    if (!detail::isValidPositiveFloat(params.repetitionPenalty) || !std::isfinite(params.presencePenalty)) {
        return std::unexpected(ErrorCode::InvalidParameter);
    }
    const std::optional<std::size_t> lBytes = detail::floatBytes(params.vocabCount);
    if (!lBytes) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes lBuf = requireMutable(params.logits, *lBytes);
    if (!lBuf) {
        return std::unexpected(lBuf.error());
    }
    if (params.seenCount == 0) {
        return {};
    }
    const std::optional<std::size_t> sBytes = detail::checkedMul(params.seenCount, sizeof(std::uint32_t));
    if (!sBytes) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::ConstBufRes sBuf = requireConst(params.seenIds, *sBytes);
    if (!sBuf) {
        return std::unexpected(sBuf.error());
    }
    runApplyTokenPenalties(**lBuf, **sBuf, params);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::topKSelect(
    BufferId outVals, BufferId outIds, BufferId x, std::size_t count, std::size_t k) noexcept
{
    if (detail::anyZero({ count, k }) || (k > 256) || (k > count)) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    const std::optional<std::size_t> xBytes  = detail::floatBytes(count);
    const std::optional<std::size_t> ovBytes = detail::floatBytes(k);
    const std::optional<std::size_t> oiBytes = detail::checkedMul(k, sizeof(std::uint32_t));
    if (!detail::allPresent(xBytes, ovBytes, oiBytes)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes ovBuf      = requireMutable(outVals, *ovBytes);
    const detail::MutBufRes oiBuf      = requireMutable(outIds, *oiBytes);
    const detail::ConstBufRes xBuf     = requireConst(x, *xBytes);
    const std::optional<ErrorCode> err = detail::firstError(ovBuf, oiBuf, xBuf);
    if (err) {
        return std::unexpected(*err);
    }
    runTopKSelect(**ovBuf, **oiBuf, **xBuf, count, k);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::hcActivateLo(
    BufferId loInject, std::size_t loDim, std::size_t hcCount, std::size_t batch, BufferId loOnlyDst) noexcept
{
    if (detail::anyZero({ loDim, hcCount, batch }))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::size_t stride               = loDim + hcCount;
    const std::optional<std::size_t> bytes = detail::floatBytes(batch * stride);
    if (!bytes)
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes buf = requireMutable(loInject, *bytes);
    if (!buf)
        return std::unexpected(buf.error());
    float* loOnlyP = nullptr;
    if (loOnlyDst != invalidBufferId) {
        const std::optional<std::size_t> loOnlyBytes = detail::floatBytes(batch * loDim);
        if (!loOnlyBytes)
            return std::unexpected(ErrorCode::InvalidSize);
        const detail::MutBufRes loOnlyBuf = requireMutable(loOnlyDst, *loOnlyBytes);
        if (!loOnlyBuf)
            return std::unexpected(loOnlyBuf.error());
        loOnlyP = static_cast<float*>(static_cast<void*>((*loOnlyBuf)->data()));
    }
    auto* p           = static_cast<float*>(static_cast<void*>((*buf)->data()));
    const float invHc = 1.0F / static_cast<float>(hcCount);
    for (std::size_t t = 0; t < batch; ++t) {
        float* row       = p + t * stride;
        float* loOnlyRow = (loOnlyP != nullptr) ? (loOnlyP + t * loDim) : nullptr;
        for (std::size_t i = 0; i < loDim; ++i) {
            const float v   = row[i] * invHc;
            const float act = v / (1.0F + std::exp(-v));
            row[i]          = act;
            if ((loOnlyRow != nullptr))
                loOnlyRow[i] = act;
        }
        for (std::size_t s = 0; s < hcCount; ++s)
            row[loDim + s] *= invHc;
    }
    return {};
}

std::expected<void, ErrorCode> CpuBackend::hcCombineStreams(const HcCombineStreamsParams& params) noexcept
{
    BufferId mixedOut     = params.mixedOut;
    BufferId xn           = params.xn;
    BufferId gate         = params.gate;
    std::size_t hcCount   = params.hcCount;
    std::size_t hiddenDim = params.hiddenDim;
    std::size_t batch     = params.batch;
    if (detail::anyZero({ hcCount, hiddenDim, batch }))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::optional<std::size_t> hcElems = detail::checkedMul(hcCount, hiddenDim);
    const std::optional<std::size_t> hcBytes = hcElems ? detail::floatBytes(batch * *hcElems) : std::nullopt;
    const std::optional<std::size_t> hBytes  = detail::floatBytes(batch * hiddenDim);
    if (!detail::allPresent(hcBytes, hBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes mB         = requireMutable(mixedOut, *hBytes);
    const detail::ConstBufRes xB       = requireConst(xn, *hcBytes);
    const detail::ConstBufRes gB       = requireConst(gate, *hcBytes);
    const std::optional<ErrorCode> err = detail::firstError(mB, xB, gB);
    if (err) {
        return std::unexpected(*err);
    }
    auto* outP        = static_cast<float*>(static_cast<void*>((*mB)->data()));
    const auto* xP    = static_cast<const float*>(static_cast<const void*>((*xB)->data()));
    const auto* gP    = static_cast<const float*>(static_cast<const void*>((*gB)->data()));
    const float invHc = 1.0F / static_cast<float>(hcCount);
    for (std::size_t t = 0; t < batch; ++t) {
        const std::size_t base = t * *hcElems;
        float* mRow            = outP + t * hiddenDim;
        for (std::size_t d = 0; d < hiddenDim; ++d) {
            float acc = 0.0F;
            for (std::size_t s = 0; s < hcCount; ++s) {
                const std::size_t idx = base + s * hiddenDim + d;
                acc += xP[idx] / (1.0F + std::exp(-gP[idx]));
            }
            mRow[d] = acc * invHc;
        }
    }
    return {};
}

std::expected<void, ErrorCode> CpuBackend::hcUpCombine(const HcUpCombineParams& params) noexcept
{
    const std::optional<ErrorCode> shapeErr = validateAndActivateHcLo(nullptr, params);
    if (shapeErr.has_value()) {
        return std::unexpected(*shapeErr);
    }
    const std::optional<std::size_t> hcElems = detail::checkedMul(params.hcCount, params.hiddenDim);
    const std::optional<std::size_t> wElems  = hcElems ? detail::checkedMul(*hcElems, params.loDim) : std::nullopt;
    const std::optional<std::size_t> wBytes
        = wElems ? detail::checkedMul(*wElems, sizeof(std::uint16_t)) : std::nullopt;
    const std::optional<std::size_t> dBytes = detail::floatBytesMul(params.batch, params.hiddenDim);
    const std::optional<std::size_t> rBytes = hcElems ? detail::floatBytesMul(params.batch, *hcElems) : std::nullopt;
    const std::optional<std::size_t> lBytes = detail::floatBytesMul(params.batch, params.loStride);
    if (!detail::allPresent(wBytes, dBytes, rBytes, lBytes)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes dB         = requireMutable(params.dst, *dBytes);
    const detail::ConstBufRes rB       = requireConst(params.resHc, *rBytes);
    const detail::ConstBufRes wB       = requireConst(params.upWeightsF16, *wBytes);
    const std::optional<ErrorCode> err = detail::firstError(dB, rB, wB);
    if (err.has_value()) {
        return std::unexpected(*err);
    }
    const float* loPtr = nullptr;
    if (params.activateLoInPlace) {
        const detail::MutBufRes lMut = requireMutable(params.loAct, *lBytes);
        if (!lMut.has_value()) {
            return std::unexpected(lMut.error());
        }
        float* loMut                          = static_cast<float*>(static_cast<void*>((*lMut)->data()));
        const std::optional<ErrorCode> actErr = validateAndActivateHcLo(loMut, params);
        if (actErr.has_value()) {
            return std::unexpected(*actErr);
        }
        loPtr = loMut;
    } else {
        const detail::ConstBufRes lB = requireConst(params.loAct, *lBytes);
        if (!lB.has_value()) {
            return std::unexpected(lB.error());
        }
        loPtr = static_cast<const float*>(static_cast<const void*>((*lB)->data()));
    }
    runHcUpCombine(static_cast<float*>(static_cast<void*>((*dB)->data())),
        static_cast<const float*>(static_cast<const void*>((*rB)->data())),
        static_cast<const std::uint16_t*>(static_cast<const void*>((*wB)->data())), loPtr, params);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::pleNormGate(const PleNormGateParams& params) noexcept
{
    if (detail::anyZero({ params.hcCount, params.hiddenDim, params.batch })) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    const std::optional<std::size_t> hcBytes  = detail::floatBytesMul(params.hcCount, params.hiddenDim);
    const std::optional<std::size_t> bhcBytes = detail::floatBytesMul3(params.batch, params.hcCount, params.hiddenDim);
    const std::optional<std::size_t> bhBytes  = detail::floatBytesMul(params.batch, params.hiddenDim);
    if (!detail::allPresent(hcBytes, bhcBytes, bhBytes)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes dB    = requireMutable(params.dstGated, *bhcBytes);
    const detail::ConstBufRes qB  = requireConst(params.resHcQuery, *bhcBytes);
    const detail::ConstBufRes kB  = requireConst(params.keyBuf, *bhcBytes);
    const detail::ConstBufRes vB  = requireConst(params.valBuf, *bhBytes);
    const detail::ConstBufRes knB = requireConst(params.keyNorm, *hcBytes);
    const detail::ConstBufRes qnB = requireConst(params.queryNorm, *hcBytes);
    if (detail::firstError(dB, qB, kB, vB, knB, qnB)) {
        return std::unexpected(ErrorCode::InvalidBuffer);
    }
    const PleNormGatePtrs ptrs { .dst = static_cast<float*>(static_cast<void*>((*dB)->data())),
        .q                            = static_cast<const float*>(static_cast<const void*>((*qB)->data())),
        .k                            = static_cast<const float*>(static_cast<const void*>((*kB)->data())),
        .v                            = static_cast<const float*>(static_cast<const void*>((*vB)->data())),
        .kn                           = static_cast<const float*>(static_cast<const void*>((*knB)->data())),
        .qn                           = static_cast<const float*>(static_cast<const void*>((*qnB)->data())) };
    runPleNormGate(ptrs, params);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::pleCircularConv1dAdd(const PleCircularConv1dAddParams& params) noexcept
{
    if (detail::anyZero({ params.hcDim, params.historyLen, params.kernelSize, params.batch })) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    const std::optional<std::size_t> bBytes = detail::floatBytesMul(params.batch, params.hcDim);
    const std::optional<std::size_t> rBytes = detail::floatBytesMul(params.historyLen, params.hcDim);
    const std::optional<std::size_t> wBytes = detail::floatBytesMul(params.hcDim, params.kernelSize);
    if (!detail::allPresent(bBytes, rBytes, wBytes)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes resB  = requireMutable(params.resHc, *bBytes);
    const detail::ConstBufRes gB  = requireConst(params.gatedVal, *bBytes);
    const detail::ConstBufRes inB = requireConst(params.convIn, *bBytes);
    const detail::MutBufRes ringB = requireMutable(params.convRing, *rBytes);
    const detail::ConstBufRes wB  = requireConst(params.convWeights, *wBytes);
    if (detail::firstError(resB, gB, inB, ringB, wB)) {
        return std::unexpected(ErrorCode::InvalidBuffer);
    }
    const PleConvPtrs ptrs { .res = static_cast<float*>(static_cast<void*>((*resB)->data())),
        .g                        = static_cast<const float*>(static_cast<const void*>((*gB)->data())),
        .in                       = static_cast<const float*>(static_cast<const void*>((*inB)->data())),
        .ring                     = static_cast<float*>(static_cast<void*>((*ringB)->data())),
        .w                        = static_cast<const float*>(static_cast<const void*>((*wB)->data())) };
    runPleCircularConv1dAdd(ptrs, params);
    return {};
}

} // namespace compute
