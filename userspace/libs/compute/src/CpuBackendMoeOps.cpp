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

/// @brief Expert routing, Hyper-Connection residual injection, and recurrent helpers.
namespace compute {

namespace {

/// @brief Executes dynamic depthwise 1D convolution for DFlash2 blocks.
/// @param[out] dstP Destination output float pointer.
/// @param[in] hP Input hidden float pointer.
/// @param[in] cP Dynamic coefficient float pointer.
/// @param[in] wP Base weight float pointer.
/// @param[in] params Convolution shape parameters.
/// @throws None (noexcept).
/// @satisfies COMP-001-10
void runDflash2DynamicConv(
    float* dstP, const float* hP, const float* cP, const float* wP, const Dflash2DynamicConvParams& params) noexcept
{
    const std::size_t nGroups = params.hiddenDim / params.groupSize;
    const std::size_t nTaps   = std::min(params.kernelSize, params.blockSize);
    for (std::size_t t = 0; t < params.blockSize; ++t) {
        for (std::size_t d = 0; d < params.hiddenDim; ++d) {
            const std::size_t g = d / params.groupSize;
            float acc           = 0.0F;
            for (std::size_t tap = 0; (tap < nTaps) && (tap <= t); ++tap) {
                const float w = wP[(params.side * params.kernelSize + tap) * params.hiddenDim + d]
                    + cP[((t * 2 + params.side) * params.kernelSize + tap) * nGroups + g];
                acc += w * hP[(t - tap) * params.hiddenDim + d];
            }
            dstP[t * params.hiddenDim + d] = acc;
        }
    }
}

/// @brief Pointer bundle for fused HC residual inject and RMSNorm.
/// @satisfies COMP-001-10
struct HcInjectNormPtrs {
    float* r; ///< In-place residual HC streams.
    float* n; ///< Normalised output streams.
    const float* b; ///< Block output vector.
    const float* l; ///< Low-rank inject logits.
    const float* w; ///< RMSNorm weights.
};

/// @brief Runs fused Hyper-Connections residual injection and grouped RMSNorm.
/// @param[in] p Pointer bundle.
/// @param[in] params Shape and normalisation parameters.
/// @throws None (noexcept).
/// @satisfies COMP-001-10
void runHcResidualInjectAndNorm(const HcInjectNormPtrs& p, const HcResidualInjectAndNormParams& params) noexcept
{
    const std::size_t groups   = (params.weightGroups == 0) ? params.hcCount : params.weightGroups;
    const std::size_t loStride = params.loDim + params.hcCount;
    const float invDim         = 1.0F / static_cast<float>(params.hiddenDim);
    for (std::size_t t = 0; t < params.batch; ++t) {
        const float* bRow = p.b + t * params.hiddenDim;
        const float* lRow = p.l + t * loStride;
        for (std::size_t s = 0; s < params.hcCount; ++s) {
            const std::size_t g    = t * params.hcCount + s;
            const std::size_t base = g * params.hiddenDim;
            const float injW       = 2.0F / (1.0F + std::exp(-lRow[params.loDim + s]));
            float sumSq            = 0.0F;
            for (std::size_t d = 0; d < params.hiddenDim; ++d) {
                const float v = p.r[base + d] + injW * bRow[d];
                p.r[base + d] = v;
                sumSq += v * v;
            }
            const float inv         = 1.0F / std::sqrt(sumSq * invDim + params.eps);
            const std::size_t wBase = params.weightBroadcast ? 0 : ((g % groups) * params.hiddenDim);
            for (std::size_t d = 0; d < params.hiddenDim; ++d) {
                p.n[base + d] = p.r[base + d] * inv * p.w[wBase + d];
            }
        }
    }
}

/// @brief Checks whether expert `e` is already in `idsP[0..k)`.
/// @param[in] idsP Selected expert ID array.
/// @param[in] k Count of selected entries.
/// @param[in] e Expert index to check.
/// @return `true` when already selected.
/// @throws None (noexcept).
/// @satisfies COMP-001-10
[[nodiscard]] bool isExpertSelected(const std::uint32_t* idsP, std::size_t k, std::uint32_t e) noexcept
{
    for (std::size_t p = 0; p < k; ++p) {
        if (idsP[p] == e) {
            return true;
        }
    }
    return false;
}

/// @brief Routes a single token to its top-K experts via softmax and renormalisation.
/// @param[out] idsP Output expert IDs (`topK` entries).
/// @param[out] wP Output normalised routing weights (`topK` entries).
/// @param[in] lP Router logits (`numExperts` entries).
/// @param[in] numExperts Total expert count.
/// @param[in] topK Number of experts to select.
/// @throws None (noexcept).
/// @satisfies COMP-001-10
void routeSingleToken(
    std::uint32_t* idsP, float* wP, const float* lP, std::size_t numExperts, std::size_t topK) noexcept
{
    float maxLogit = lP[0];
    for (std::size_t e = 1; e < numExperts; ++e) {
        maxLogit = std::max(maxLogit, lP[e]);
    }
    float sumExp = 0.0F;
    for (std::size_t e = 0; e < numExperts; ++e) {
        sumExp += std::exp(lP[e] - maxLogit);
    }
    const float invSum = (sumExp > 0.0F) ? (1.0F / sumExp) : 0.0F;
    float topSum       = 0.0F;
    for (std::size_t k = 0; k < topK; ++k) {
        std::uint32_t bestIdx = 0;
        float bestProb        = -1.0F;
        for (std::size_t e = 0; e < numExperts; ++e) {
            if (isExpertSelected(idsP, k, static_cast<std::uint32_t>(e))) {
                continue;
            }
            const float prob = std::exp(lP[e] - maxLogit) * invSum;
            if (prob > bestProb) {
                bestProb = prob;
                bestIdx  = static_cast<std::uint32_t>(e);
            }
        }
        idsP[k] = bestIdx;
        wP[k]   = bestProb;
        topSum += bestProb;
    }
    const float invTop = (topSum > 0.0F) ? (1.0F / topSum) : 0.0F;
    for (std::size_t k = 0; k < topK; ++k) {
        wP[k] *= invTop;
    }
}

} // namespace

std::expected<void, ErrorCode> CpuBackend::hcStreamMean(
    BufferId dst, BufferId resHc, std::size_t hcCount, std::size_t hiddenDim, std::size_t batch) noexcept
{
    return hcStreamMeanStrided({ dst, resHc, hcCount, hiddenDim, hiddenDim, 0U, batch });
}

namespace {

/// @brief Computes overflow-checked destination byte size for `hcStreamMeanStrided`.
/// @param[in] params Strided stream-mean parameters.
/// @param[in] stride Resolved destination row stride in floats.
/// @return Required destination byte count, or `std::nullopt` on overflow.
/// @throws None (noexcept).
/// @satisfies COMP-001-10
[[nodiscard]] std::optional<std::size_t> hcStreamMeanDstBytes(
    const HcStreamMeanStridedParams& params, std::size_t stride) noexcept
{
    const std::optional<std::size_t> rowSpan = detail::checkedMul(params.batch - 1U, stride);
    const std::size_t tailElems              = params.dstOffset + params.hiddenDim;
    if (!rowSpan.has_value() || (*rowSpan > (std::numeric_limits<std::size_t>::max() - tailElems)))
        return std::nullopt;
    return detail::floatBytes(*rowSpan + tailElems);
}

} // namespace

std::expected<void, ErrorCode> CpuBackend::hcStreamMeanStrided(const HcStreamMeanStridedParams& params) noexcept
{
    if (detail::anyZero({ params.hcCount, params.hiddenDim, params.batch }))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::size_t stride = (params.dstStride != 0U) ? params.dstStride : params.hiddenDim;
    if ((params.dstOffset > stride) || (params.hiddenDim > (stride - params.dstOffset)))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::optional<std::size_t> dBytes = hcStreamMeanDstBytes(params, stride);
    const std::optional<std::size_t> rElems = detail::checkedMul(params.batch, params.hcCount);
    const std::optional<std::size_t> rBytes = rElems ? detail::floatBytesMul(*rElems, params.hiddenDim) : std::nullopt;
    if (!detail::allPresent(dBytes, rBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dB   = requireMutable(params.dst, *dBytes);
    const detail::ConstBufRes rB = requireConst(params.resHc, *rBytes);
    if (!detail::allPresent(dB, rB))
        return std::unexpected(ErrorCode::InvalidBuffer);
    auto* dstP        = static_cast<float*>(static_cast<void*>((*dB)->data()));
    const auto* resP  = static_cast<const float*>(static_cast<const void*>((*rB)->data()));
    const float invHc = 1.0F / static_cast<float>(params.hcCount);
    for (std::size_t t = 0U; t < params.batch; ++t) {
        const std::size_t base    = t * params.hcCount * params.hiddenDim;
        const std::size_t dstBase = t * stride + params.dstOffset;
        for (std::size_t d = 0U; d < params.hiddenDim; ++d) {
            float acc = 0.0F;
            for (std::size_t s = 0U; s < params.hcCount; ++s)
                acc += resP[base + s * params.hiddenDim + d];
            dstP[dstBase + d] = acc * invHc;
        }
    }
    return {};
}

std::expected<void, ErrorCode> CpuBackend::dflash2DynamicConv(const Dflash2DynamicConvParams& params) noexcept
{
    if (detail::anyZero({ params.hiddenDim, params.blockSize, params.kernelSize, params.groupSize })
        || ((params.hiddenDim % params.groupSize) != 0) || (params.side > 1)) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    const std::size_t nGroups               = params.hiddenDim / params.groupSize;
    const std::optional<std::size_t> hBytes = detail::floatBytesMul(params.blockSize, params.hiddenDim);
    const std::optional<std::size_t> cBytes = detail::floatBytesMul(params.blockSize, 2 * params.kernelSize * nGroups);
    const std::optional<std::size_t> bBytes = detail::floatBytesMul(2 * params.kernelSize, params.hiddenDim);
    if (!detail::allPresent(hBytes, cBytes, bBytes)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes dB   = requireMutable(params.dst, *hBytes);
    const detail::ConstBufRes hB = requireConst(params.hidden, *hBytes);
    const detail::ConstBufRes cB = requireConst(params.dynamicCoeffs, *cBytes);
    const detail::ConstBufRes wB = requireConst(params.baseWeights, *bBytes);
    if (detail::firstError(dB, hB, cB, wB)) {
        return std::unexpected(ErrorCode::InvalidBuffer);
    }
    runDflash2DynamicConv(static_cast<float*>(static_cast<void*>((*dB)->data())),
        static_cast<const float*>(static_cast<const void*>((*hB)->data())),
        static_cast<const float*>(static_cast<const void*>((*cB)->data())),
        static_cast<const float*>(static_cast<const void*>((*wB)->data())), params);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::hcResidualInject(const HcResidualInjectParams& params) noexcept
{
    BufferId resHc        = params.resHc;
    BufferId blockOut     = params.blockOut;
    BufferId loInject     = params.loInject;
    std::size_t loDim     = params.loDim;
    std::size_t hcCount   = params.hcCount;
    std::size_t hiddenDim = params.hiddenDim;
    std::size_t batch     = params.batch;
    if (detail::anyZero({ hcCount, hiddenDim, batch }))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::optional<std::size_t> hcElems = detail::checkedMul(hcCount, hiddenDim);
    const std::size_t loStride               = loDim + hcCount;
    const std::optional<std::size_t> hcBytes = hcElems ? detail::floatBytes(batch * *hcElems) : std::nullopt;
    const std::optional<std::size_t> hBytes  = detail::floatBytes(batch * hiddenDim);
    const std::optional<std::size_t> loBytes = detail::floatBytes(batch * loStride);
    if (!detail::allPresent(hcBytes, hBytes, loBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes rB         = requireMutable(resHc, *hcBytes);
    const detail::ConstBufRes bB       = requireConst(blockOut, *hBytes);
    const detail::ConstBufRes lB       = requireConst(loInject, *loBytes);
    const std::optional<ErrorCode> err = detail::firstError(rB, bB, lB);
    if (err) {
        return std::unexpected(*err);
    }
    auto* rP       = static_cast<float*>(static_cast<void*>((*rB)->data()));
    const auto* bP = static_cast<const float*>(static_cast<const void*>((*bB)->data()));
    const auto* lP = static_cast<const float*>(static_cast<const void*>((*lB)->data()));
    for (std::size_t t = 0; t < batch; ++t) {
        float* rRow       = rP + t * *hcElems;
        const float* bRow = bP + t * hiddenDim;
        const float* lRow = lP + t * loStride;
        for (std::size_t s = 0; s < hcCount; ++s) {
            const float w          = 2.0F / (1.0F + std::exp(-lRow[loDim + s]));
            const std::size_t base = s * hiddenDim;
            for (std::size_t d = 0; d < hiddenDim; ++d)
                rRow[base + d] += w * bRow[d];
        }
    }
    return {};
}

std::expected<void, ErrorCode> CpuBackend::hcResidualInjectAndNorm(const HcResidualInjectAndNormParams& params) noexcept
{
    if (detail::anyZero({ params.hcCount, params.hiddenDim, params.batch })) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    if (!detail::isValidPositiveFloat(params.eps)) {
        return std::unexpected(ErrorCode::InvalidParameter);
    }
    const std::size_t groups                 = (params.weightGroups == 0) ? params.hcCount : params.weightGroups;
    const std::optional<std::size_t> hcBytes = detail::floatBytesMul3(params.batch, params.hcCount, params.hiddenDim);
    const std::optional<std::size_t> hBytes  = detail::floatBytesMul(params.batch, params.hiddenDim);
    const std::optional<std::size_t> loBytes = detail::floatBytesMul(params.batch, params.loDim + params.hcCount);
    const std::optional<std::size_t> wBytes
        = detail::floatBytesMul(params.weightBroadcast ? 1 : groups, params.hiddenDim);
    if (!detail::allPresent(hcBytes, hBytes, loBytes, wBytes)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes rB         = requireMutable(params.resHc, *hcBytes);
    const detail::MutBufRes nB         = requireMutable(params.normOut, *hcBytes);
    const detail::ConstBufRes bB       = requireConst(params.blockOut, *hBytes);
    const detail::ConstBufRes lB       = requireConst(params.loInject, *loBytes);
    const detail::ConstBufRes wB       = requireConst(params.normWeight, *wBytes);
    const std::optional<ErrorCode> err = detail::firstError(rB, nB, bB, lB, wB);
    if (err) {
        return std::unexpected(*err);
    }
    const HcInjectNormPtrs ptrs { .r = static_cast<float*>(static_cast<void*>((*rB)->data())),
        .n                           = static_cast<float*>(static_cast<void*>((*nB)->data())),
        .b                           = static_cast<const float*>(static_cast<const void*>((*bB)->data())),
        .l                           = static_cast<const float*>(static_cast<const void*>((*lB)->data())),
        .w                           = static_cast<const float*>(static_cast<const void*>((*wB)->data())) };
    runHcResidualInjectAndNorm(ptrs, params);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::moeTopKRouter(const MoeTopKRouterParams& params) noexcept
{
    if (detail::anyZero({ params.numExperts, params.topK, params.batch }) || (params.topK > params.numExperts)
        || (params.topK > 16)) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    const std::optional<std::size_t> idBytes = detail::checkedMul(params.batch * params.topK, sizeof(std::uint32_t));
    const std::optional<std::size_t> wBytes  = detail::floatBytesMul(params.batch, params.topK);
    const std::optional<std::size_t> lBytes  = detail::floatBytesMul(params.batch, params.numExperts);
    if (!detail::allPresent(idBytes, wBytes, lBytes)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes iB         = requireMutable(params.expertIdsOut, *idBytes);
    const detail::MutBufRes wB         = requireMutable(params.expertWeightsOut, *wBytes);
    const detail::ConstBufRes lB       = requireConst(params.routerLogits, *lBytes);
    const std::optional<ErrorCode> err = detail::firstError(iB, wB, lB);
    if (err) {
        return std::unexpected(*err);
    }
    auto* idsAll     = static_cast<std::uint32_t*>(static_cast<void*>((*iB)->data()));
    auto* wAll       = static_cast<float*>(static_cast<void*>((*wB)->data()));
    const auto* lAll = static_cast<const float*>(static_cast<const void*>((*lB)->data()));
    for (std::size_t t = 0; t < params.batch; ++t) {
        routeSingleToken(idsAll + t * params.topK, wAll + t * params.topK, lAll + t * params.numExperts,
            params.numExperts, params.topK);
    }
    return {};
}

std::expected<void, ErrorCode> CpuBackend::moeWeightedCombine(const MoeWeightedCombineParams& params) noexcept
{
    BufferId dst             = params.dst;
    BufferId expertOuts      = params.expertOuts;
    BufferId expertWeights   = params.expertWeights;
    BufferId sharedOut       = params.sharedOut;
    BufferId sharedGateLogit = params.sharedGateLogit;
    std::size_t hiddenDim    = params.hiddenDim;
    std::size_t topK         = params.topK;
    std::size_t batch        = params.batch;
    if (detail::anyZero({ hiddenDim, topK, batch }))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::optional<std::size_t> hBytes = detail::floatBytes(batch * hiddenDim);
    const std::optional<std::size_t> eBytes = detail::floatBytes(batch * topK * hiddenDim);
    const std::optional<std::size_t> wBytes = detail::floatBytes(batch * topK);
    const std::optional<std::size_t> gBytes = detail::floatBytes(batch);
    if (!detail::allPresent(hBytes, eBytes, wBytes, gBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dB         = requireMutable(dst, *hBytes);
    const detail::ConstBufRes eoB      = requireConst(expertOuts, *eBytes);
    const detail::ConstBufRes ewB      = requireConst(expertWeights, *wBytes);
    const detail::ConstBufRes sB       = requireConst(sharedOut, *hBytes);
    const detail::ConstBufRes sgB      = requireConst(sharedGateLogit, *gBytes);
    const std::optional<ErrorCode> err = detail::firstError(dB, eoB, ewB, sB, sgB);
    if (err) {
        return std::unexpected(*err);
    }

    auto* outP      = static_cast<float*>(static_cast<void*>((*dB)->data()));
    const auto* eoP = static_cast<const float*>(static_cast<const void*>((*eoB)->data()));
    const auto* ewP = static_cast<const float*>(static_cast<const void*>((*ewB)->data()));
    const auto* sP  = static_cast<const float*>(static_cast<const void*>((*sB)->data()));
    const auto* sgP = static_cast<const float*>(static_cast<const void*>((*sgB)->data()));

    for (std::size_t t = 0; t < batch; ++t) {
        const float shScale     = 1.0F / (1.0F + std::exp(-sgP[t]));
        const std::size_t hBase = t * hiddenDim;
        const std::size_t wBase = t * topK;
        for (std::size_t d = 0; d < hiddenDim; ++d) {
            float acc = sP[hBase + d] * shScale;
            for (std::size_t k = 0; k < topK; ++k)
                acc += eoP[(wBase + k) * hiddenDim + d] * ewP[wBase + k];
            outP[hBase + d] = acc;
        }
    }
    return {};
}

std::expected<void, ErrorCode> CpuBackend::moeBuildExpertSchedule(BufferId expertOffsets, BufferId sortedSlots,
    BufferId expertIds, std::size_t activeCount, std::size_t numExperts) noexcept
{
    if (detail::anyZero({ activeCount, numExperts }))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::optional<std::size_t> offBytes  = detail::checkedMul(numExperts + 1, sizeof(std::uint32_t));
    const std::optional<std::size_t> slotBytes = detail::checkedMul(activeCount, sizeof(std::uint32_t));
    if (!detail::allPresent(offBytes, slotBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes offB       = requireMutable(expertOffsets, *offBytes);
    const detail::MutBufRes slotB      = requireMutable(sortedSlots, *slotBytes);
    const detail::ConstBufRes idB      = requireConst(expertIds, *slotBytes);
    const std::optional<ErrorCode> err = detail::firstError(offB, slotB, idB);
    if (err) {
        return std::unexpected(*err);
    }

    auto* offs      = static_cast<std::uint32_t*>(static_cast<void*>((*offB)->data()));
    auto* slots     = static_cast<std::uint32_t*>(static_cast<void*>((*slotB)->data()));
    const auto* ids = static_cast<const std::uint32_t*>(static_cast<const void*>((*idB)->data()));

    // Build CSR offsets: count -> exclusive prefix sum -> scatter active slot indices.
    std::fill(offs, offs + numExperts + 1, 0U);
    for (std::size_t k = 0; k < activeCount; ++k) {
        if (ids[k] >= numExperts)
            return std::unexpected(ErrorCode::OutOfBounds);
        ++offs[ids[k] + 1];
    }
    for (std::size_t e = 0; e < numExperts; ++e)
        offs[e + 1] += offs[e];

    std::vector<std::uint32_t> cursor(offs, offs + numExperts);
    for (std::size_t k = 0; k < activeCount; ++k)
        slots[cursor[ids[k]]++] = static_cast<std::uint32_t>(k);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::moeGroupedFusedSwiGlu(const MoeGroupedFusedSwiGluParams& params) noexcept
{
    BufferId dst                = params.dst;
    BufferId gateWeights        = params.gateWeights;
    BufferId upWeights          = params.upWeights;
    gguf::TensorType weightType = params.weightType;
    BufferId x                  = params.x;
    BufferId expertIds          = params.expertIds;
    BufferId expertOffsets      = params.expertOffsets;
    BufferId sortedSlots        = params.sortedSlots;
    std::size_t rows            = params.rows;
    std::size_t cols            = params.cols;
    std::size_t numExperts      = params.numExperts;
    std::size_t activeCount     = params.activeCount;
    std::size_t topK            = params.topK;
    if (detail::anyZero({ rows, cols, numExperts, activeCount }))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::optional<std::size_t> offBytes  = detail::checkedMul(numExperts + 1, sizeof(std::uint32_t));
    const std::optional<std::size_t> slotBytes = detail::checkedMul(activeCount, sizeof(std::uint32_t));
    if (!detail::allPresent(offBytes, slotBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    if (!requireConst(expertOffsets, *offBytes) || !requireConst(sortedSlots, *slotBytes))
        return std::unexpected(ErrorCode::InvalidBuffer);
    return moeFusedSwiGlu({ dst, gateWeights, upWeights, weightType, x, expertIds, rows, cols, activeCount, topK });
}

std::expected<void, ErrorCode> CpuBackend::moeGroupedMatMul(const MoeGroupedMatMulParams& params) noexcept
{
    BufferId dst                = params.dst;
    BufferId weights            = params.weights;
    gguf::TensorType weightType = params.weightType;
    BufferId x                  = params.x;
    BufferId expertIds          = params.expertIds;
    BufferId expertOffsets      = params.expertOffsets;
    BufferId sortedSlots        = params.sortedSlots;
    std::size_t rows            = params.rows;
    std::size_t cols            = params.cols;
    std::size_t numExperts      = params.numExperts;
    std::size_t activeCount     = params.activeCount;
    std::size_t xGroupSize      = params.xGroupSize;
    if (detail::anyZero({ rows, cols, numExperts, activeCount }))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::optional<std::size_t> offBytes  = detail::checkedMul(numExperts + 1, sizeof(std::uint32_t));
    const std::optional<std::size_t> slotBytes = detail::checkedMul(activeCount, sizeof(std::uint32_t));
    if (!detail::allPresent(offBytes, slotBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    if (!requireConst(expertOffsets, *offBytes) || !requireConst(sortedSlots, *slotBytes))
        return std::unexpected(ErrorCode::InvalidBuffer);
    return moeMatVec({ dst, weights, weightType, x, expertIds, rows, cols, activeCount, xGroupSize == 1, xGroupSize });
}

std::expected<void, ErrorCode> CpuBackend::mtpConcatHc(const MtpConcatHcParams& params) noexcept
{
    BufferId dst          = params.dst;
    BufferId eNorm        = params.eNorm;
    BufferId hNorm        = params.hNorm;
    std::size_t hcCount   = params.hcCount;
    std::size_t hiddenDim = params.hiddenDim;
    std::size_t batch     = params.batch;
    if (detail::anyZero({ hcCount, hiddenDim, batch }))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::optional<std::size_t> bHc    = detail::checkedMul(batch, hcCount);
    const std::optional<std::size_t> eElems = detail::checkedMul(batch, hiddenDim);
    const std::optional<std::size_t> hElems = bHc ? detail::checkedMul(*bHc, hiddenDim) : std::nullopt;
    const std::optional<std::size_t> dElems = hElems ? detail::checkedMul(*hElems, 2) : std::nullopt;
    const std::optional<std::size_t> eBytes = eElems ? detail::floatBytes(*eElems) : std::nullopt;
    const std::optional<std::size_t> hBytes = hElems ? detail::floatBytes(*hElems) : std::nullopt;
    const std::optional<std::size_t> dBytes = dElems ? detail::floatBytes(*dElems) : std::nullopt;
    if (!detail::allPresent(eBytes, hBytes, dBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dB         = requireMutable(dst, *dBytes);
    const detail::ConstBufRes eB       = requireConst(eNorm, *eBytes);
    const detail::ConstBufRes hB       = requireConst(hNorm, *hBytes);
    const std::optional<ErrorCode> err = detail::firstError(dB, eB, hB);
    if (err) {
        return std::unexpected(*err);
    }
    auto* dPtr       = static_cast<float*>(static_cast<void*>((*dB)->data()));
    const auto* ePtr = static_cast<const float*>(static_cast<const void*>((*eB)->data()));
    const auto* hPtr = static_cast<const float*>(static_cast<const void*>((*hB)->data()));
    for (std::size_t b = 0; b < batch; ++b) {
        const float* eRow = ePtr + b * hiddenDim;
        for (std::size_t s = 0; s < hcCount; ++s) {
            const std::size_t rowIdx = b * hcCount + s;
            const float* hRow        = hPtr + rowIdx * hiddenDim;
            float* dRow              = dPtr + rowIdx * (2 * hiddenDim);
            // Qwen4 graph_mtp concatenates e_norm FIRST, h_norm SECOND along dim 0.
            std::memcpy(dRow, eRow, hiddenDim * sizeof(float));
            std::memcpy(dRow + hiddenDim, hRow, hiddenDim * sizeof(float));
        }
    }
    return {};
}

} // namespace compute
