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

/// @brief Extended batched matrix multiplication, Q8_0, IQ4_XS, and MoE matvec dispatch.
namespace compute {

namespace {

/// @brief Divide two unsigned sizes, rounding up without overflow.
/// @param[in] num Dividend value.
/// @param[in] den Non-zero divisor value.
/// @return Ceiling quotient of `num / den`.
/// @throws None (noexcept).
/// @satisfies COMP-001-07
[[nodiscard]] constexpr std::size_t ceilDiv(std::size_t num, std::size_t den) noexcept
{
    return (num / den) + (((num % den) != 0U) ? 1U : 0U);
}

/// @brief Pointer bundle for fused Hyper-Connections Q8_0 up-combine.
/// @satisfies COMP-002-05
struct HcUpCombineQ80Ptrs {
    float* dstP; ///< Output float pointer.
    const float* rhP; ///< Residual HC stream float pointer.
    const std::byte* wP; ///< Q8_0 up-weight byte pointer.
    float* loP; ///< Low-rank projection and inject logit pointer.
};

/// @brief Computes fused Hyper-Connections Q8_0 up-combine kernel over `params.batch` tokens.
/// @param[in] ptrs Buffer pointer bundle.
/// @param[in] params Shape parameters.
/// @return Void on success, or `ErrorCode::BackendFailure` on scratch allocation failure.
/// @throws None (noexcept).
/// @satisfies COMP-002-05
[[nodiscard]] std::expected<void, ErrorCode> runHcUpCombineQ80(
    const HcUpCombineQ80Ptrs& ptrs, const HcUpCombineQ80Params& params) noexcept
{
    const std::size_t loStride = params.loDim + params.hcCount;
    const std::size_t hcElems  = params.hcCount * params.hiddenDim;
    const std::size_t rowBytes = (params.loDim / gguf::q80BlockElements) * gguf::q80BlockBytes;
    const float invHc          = 1.0F / static_cast<float>(params.hcCount);
    float stackLo[1024] {};
    std::vector<float> heapLo;
    float* loAct = stackLo;
    if (params.loDim > 1024) {
        try {
            heapLo.resize(params.loDim);
        } catch (...) {
            return std::unexpected(ErrorCode::BackendFailure);
        }
        loAct = heapLo.data();
    }
    for (std::size_t t = 0; t < params.batch; ++t) {
        float* loRow = ptrs.loP + t * loStride;
        for (std::size_t j = 0; j < params.loDim; ++j) {
            const float v = loRow[j] * invHc;
            loAct[j]      = v / (1.0F + std::exp(-v));
        }
        for (std::size_t s = 0; s < params.hcCount; ++s) {
            loRow[params.loDim + s] *= invHc;
        }
        const float* rhBase = ptrs.rhP + t * hcElems;
        float* dRow         = ptrs.dstP + t * params.hiddenDim;
        for (std::size_t d = 0; d < params.hiddenDim; ++d) {
            float sum = 0.0F;
            for (std::size_t s = 0; s < params.hcCount; ++s) {
                const float gate = dotQuantizedRow(
                    ptrs.wP + (s * params.hiddenDim + d) * rowBytes, gguf::TensorType::Q8_0, loAct, params.loDim);
                sum += (1.0F / (1.0F + std::exp(-gate))) * rhBase[s * params.hiddenDim + d];
            }
            dRow[d] = sum * invHc;
        }
    }
    return {};
}

} // namespace

std::expected<void, ErrorCode> CpuBackend::embeddingLookupBatchF32(const EmbeddingBatchParams& params) noexcept
{
    BufferId dst          = params.dst;
    BufferId weights      = params.weights;
    BufferId tokenIds     = params.tokenIds;
    std::size_t vocabSize = params.vocabSize;
    std::size_t cols      = params.cols;
    std::size_t batch     = params.batch;
    if (detail::anyZero({ batch, cols, vocabSize }))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::optional<std::size_t> dElems   = detail::checkedMul(batch, cols);
    const std::optional<std::size_t> rowBytes = detail::floatBytes(cols);
    const std::optional<std::size_t> dBytes   = dElems ? detail::floatBytes(*dElems) : std::nullopt;
    const std::optional<std::size_t> srcBytes = rowBytes ? detail::checkedMul(vocabSize, *rowBytes) : std::nullopt;
    const std::optional<std::size_t> idBytes  = detail::checkedMul(batch, sizeof(std::uint32_t));
    if (!detail::allPresent(rowBytes, dBytes, srcBytes, idBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dBuf       = requireMutable(dst, *dBytes);
    const detail::ConstBufRes eBuf     = requireConst(weights, *srcBytes);
    const detail::ConstBufRes idBuf    = requireConst(tokenIds, *idBytes);
    const std::optional<ErrorCode> err = detail::firstError(dBuf, eBuf, idBuf);
    if (err) {
        return std::unexpected(*err);
    }
    for (std::size_t t = 0; t < batch; ++t) {
        if (detail::readU32(**idBuf, t) >= vocabSize)
            return std::unexpected(ErrorCode::OutOfBounds);
    }
    std::span<const std::uint32_t> ids(
        static_cast<const std::uint32_t*>(static_cast<const void*>((*idBuf)->data())), batch);
    generic::embeddingLookupBatchF32(**dBuf, **eBuf, ids, cols);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::embeddingLookupBatchQ4K(const EmbeddingBatchParams& params) noexcept
{
    BufferId dst          = params.dst;
    BufferId q4kWeights   = params.weights;
    BufferId tokenIds     = params.tokenIds;
    std::size_t vocabSize = params.vocabSize;
    std::size_t cols      = params.cols;
    std::size_t batch     = params.batch;
    if (detail::anyZero({ batch, cols, vocabSize }) || ((cols % gguf::superBlockElements) != 0))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::size_t blocksPerRow            = cols / gguf::superBlockElements;
    const std::optional<std::size_t> rowBytes = detail::checkedMul(blocksPerRow, gguf::q4KBlockBytes);
    const std::optional<std::size_t> dElems   = detail::checkedMul(batch, cols);
    const std::optional<std::size_t> dBytes   = dElems ? detail::floatBytes(*dElems) : std::nullopt;
    const std::optional<std::size_t> srcBytes = rowBytes ? detail::checkedMul(vocabSize, *rowBytes) : std::nullopt;
    const std::optional<std::size_t> idBytes  = detail::checkedMul(batch, sizeof(std::uint32_t));
    if (!detail::allPresent(rowBytes, dBytes, srcBytes, idBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dBuf       = requireMutable(dst, *dBytes);
    const detail::ConstBufRes eBuf     = requireConst(q4kWeights, *srcBytes);
    const detail::ConstBufRes idBuf    = requireConst(tokenIds, *idBytes);
    const std::optional<ErrorCode> err = detail::firstError(dBuf, eBuf, idBuf);
    if (err) {
        return std::unexpected(*err);
    }
    for (std::size_t t = 0; t < batch; ++t) {
        if (detail::readU32(**idBuf, t) >= vocabSize)
            return std::unexpected(ErrorCode::OutOfBounds);
    }
    std::span<const std::uint32_t> ids(
        static_cast<const std::uint32_t*>(static_cast<const void*>((*idBuf)->data())), batch);
    generic::embeddingLookupBatchQ4K(**dBuf, **eBuf, ids, cols);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::embeddingLookupBatchQ5K(const EmbeddingBatchParams& params) noexcept
{
    BufferId dst          = params.dst;
    BufferId q5kWeights   = params.weights;
    BufferId tokenIds     = params.tokenIds;
    std::size_t vocabSize = params.vocabSize;
    std::size_t cols      = params.cols;
    std::size_t batch     = params.batch;
    if (detail::anyZero({ batch, cols, vocabSize }) || ((cols % gguf::superBlockElements) != 0))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::size_t blocksPerRow            = cols / gguf::superBlockElements;
    const std::optional<std::size_t> rowBytes = detail::checkedMul(blocksPerRow, gguf::q5KBlockBytes);
    const std::optional<std::size_t> dElems   = detail::checkedMul(batch, cols);
    const std::optional<std::size_t> dBytes   = dElems ? detail::floatBytes(*dElems) : std::nullopt;
    const std::optional<std::size_t> srcBytes = rowBytes ? detail::checkedMul(vocabSize, *rowBytes) : std::nullopt;
    const std::optional<std::size_t> idBytes  = detail::checkedMul(batch, sizeof(std::uint32_t));
    if (!detail::allPresent(rowBytes, dBytes, srcBytes, idBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dBuf       = requireMutable(dst, *dBytes);
    const detail::ConstBufRes eBuf     = requireConst(q5kWeights, *srcBytes);
    const detail::ConstBufRes idBuf    = requireConst(tokenIds, *idBytes);
    const std::optional<ErrorCode> err = detail::firstError(dBuf, eBuf, idBuf);
    if (err) {
        return std::unexpected(*err);
    }
    for (std::size_t t = 0; t < batch; ++t) {
        if (detail::readU32(**idBuf, t) >= vocabSize)
            return std::unexpected(ErrorCode::OutOfBounds);
    }
    std::span<const std::uint32_t> ids(
        static_cast<const std::uint32_t*>(static_cast<const void*>((*idBuf)->data())), batch);
    generic::embeddingLookupBatchQ5K(**dBuf, **eBuf, ids, cols);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::embeddingLookupBatchQ6K(const EmbeddingBatchParams& params) noexcept
{
    BufferId dst          = params.dst;
    BufferId q6kWeights   = params.weights;
    BufferId tokenIds     = params.tokenIds;
    std::size_t vocabSize = params.vocabSize;
    std::size_t cols      = params.cols;
    std::size_t batch     = params.batch;
    if (detail::anyZero({ batch, cols, vocabSize }) || ((cols % gguf::superBlockElements) != 0))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::size_t blocksPerRow            = cols / gguf::superBlockElements;
    const std::optional<std::size_t> rowBytes = detail::checkedMul(blocksPerRow, gguf::q6KBlockBytes);
    const std::optional<std::size_t> dElems   = detail::checkedMul(batch, cols);
    const std::optional<std::size_t> dBytes   = dElems ? detail::floatBytes(*dElems) : std::nullopt;
    const std::optional<std::size_t> srcBytes = rowBytes ? detail::checkedMul(vocabSize, *rowBytes) : std::nullopt;
    const std::optional<std::size_t> idBytes  = detail::checkedMul(batch, sizeof(std::uint32_t));
    if (!detail::allPresent(rowBytes, dBytes, srcBytes, idBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dBuf       = requireMutable(dst, *dBytes);
    const detail::ConstBufRes eBuf     = requireConst(q6kWeights, *srcBytes);
    const detail::ConstBufRes idBuf    = requireConst(tokenIds, *idBytes);
    const std::optional<ErrorCode> err = detail::firstError(dBuf, eBuf, idBuf);
    if (err) {
        return std::unexpected(*err);
    }
    for (std::size_t t = 0; t < batch; ++t) {
        if (detail::readU32(**idBuf, t) >= vocabSize)
            return std::unexpected(ErrorCode::OutOfBounds);
    }
    std::span<const std::uint32_t> ids(
        static_cast<const std::uint32_t*>(static_cast<const void*>((*idBuf)->data())), batch);
    generic::embeddingLookupBatchQ6K(**dBuf, **eBuf, ids, cols);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::matVecQ80(
    BufferId dst, BufferId q80Weights, BufferId vec, std::size_t rows, std::size_t cols) noexcept
{
    return matMatQ80({ dst, q80Weights, vec, rows, cols, 1 });
}

std::expected<void, ErrorCode> CpuBackend::matVecIQ4XS(
    BufferId dst, BufferId iq4xsWeights, BufferId vec, std::size_t rows, std::size_t cols) noexcept
{
    return matMatIQ4XS({ dst, iq4xsWeights, vec, rows, cols, 1 });
}

std::expected<void, ErrorCode> CpuBackend::matMatIQ4XS(const MatMatParams& params) noexcept
{
    if (detail::anyZero({ params.rows, params.cols, params.batch })
        || ((params.cols % gguf::iq4XsBlockElements) != 0)) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    const std::optional<std::size_t> totalBlocks
        = detail::checkedMul(params.rows, params.cols / gguf::iq4XsBlockElements);
    const std::optional<std::size_t> wBytes
        = totalBlocks ? detail::checkedMul(*totalBlocks, gguf::iq4XsBlockBytes) : std::nullopt;
    const std::optional<std::size_t> xBytes = detail::floatBytesMul(params.batch, params.cols);
    const std::optional<std::size_t> dBytes = detail::floatBytesMul(params.batch, params.rows);
    if (!detail::allPresent(wBytes, xBytes, dBytes)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes dBuf       = requireMutable(params.dst, *dBytes);
    const detail::ConstBufRes wBuf     = requireConst(params.weights, *wBytes);
    const detail::ConstBufRes xBuf     = requireConst(params.mat, *xBytes);
    const std::optional<ErrorCode> err = detail::firstError(dBuf, wBuf, xBuf);
    if (err) {
        return std::unexpected(*err);
    }
    const std::size_t rowBytes = (params.cols / gguf::iq4XsBlockElements) * gguf::iq4XsBlockBytes;
    auto* dstP                 = static_cast<float*>(static_cast<void*>((*dBuf)->data()));
    const std::byte* wP        = (*wBuf)->data();
    const auto* xP             = static_cast<const float*>(static_cast<const void*>((*xBuf)->data()));
    for (std::size_t t = 0; t < params.batch; ++t) {
        const float* xRow = xP + t * params.cols;
        float* dRow       = dstP + t * params.rows;
        for (std::size_t r = 0; r < params.rows; ++r) {
            dRow[r] = dotQuantizedRow(wP + r * rowBytes, gguf::TensorType::IQ4_XS, xRow, params.cols);
        }
    }
    return {};
}

std::expected<void, ErrorCode> CpuBackend::matMatQ80(const MatMatParams& params) noexcept
{
    if (detail::anyZero({ params.rows, params.cols, params.batch }) || ((params.cols % gguf::q80BlockElements) != 0)) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    const std::optional<std::size_t> totalBlocks
        = detail::checkedMul(params.rows, params.cols / gguf::q80BlockElements);
    const std::optional<std::size_t> wBytes
        = totalBlocks ? detail::checkedMul(*totalBlocks, gguf::q80BlockBytes) : std::nullopt;
    const std::optional<std::size_t> xBytes = detail::floatBytesMul(params.batch, params.cols);
    const std::optional<std::size_t> dBytes = detail::floatBytesMul(params.batch, params.rows);
    if (!detail::allPresent(wBytes, xBytes, dBytes)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes dBuf       = requireMutable(params.dst, *dBytes);
    const detail::ConstBufRes wBuf     = requireConst(params.weights, *wBytes);
    const detail::ConstBufRes xBuf     = requireConst(params.mat, *xBytes);
    const std::optional<ErrorCode> err = detail::firstError(dBuf, wBuf, xBuf);
    if (err) {
        return std::unexpected(*err);
    }
    const ::generic::MatMatArgs args { **dBuf, **wBuf, **xBuf, params.rows, params.cols, params.batch };
    if (m_tier == CpuKernelTier::AmdZen3) {
        if (params.batch == 1) {
            amd::zen3::matVecQ80(m_pool->pool, { **dBuf, **wBuf, **xBuf, params.rows, params.cols });
        } else {
            amd::zen3::matMatQ80(m_pool->pool, args);
        }
    } else if (m_tier == CpuKernelTier::X8664Generic) {
        if (params.batch == 1) {
            x86_64::generic::matVecQ80(m_pool->pool, { **dBuf, **wBuf, **xBuf, params.rows, params.cols });
        } else {
            x86_64::generic::matMatQ80(m_pool->pool, args);
        }
    } else if (params.batch == 1) {
        generic::matVecQ80(**dBuf, **wBuf, **xBuf, params.rows, params.cols);
    } else {
        generic::matMatQ80(args);
    }
    return {};
}

/// @satisfies COMP-002-05
float dotQuantizedRow(const std::byte* src, gguf::TensorType type, const float* vec, std::size_t cols) noexcept
{
    if (!(src != nullptr) || !(vec != nullptr) || (cols == 0)) {
        return 0.0F;
    }
    static const bool useZen3 = amd::zen3::isAvailable();
    if (useZen3) {
        const std::optional<float> fast = detail::dotRowZen3Opt(src, type, vec, cols);
        if (fast) {
            return *fast;
        }
    }
    if ((type == gguf::TensorType::F32) || (type == gguf::TensorType::F16) || (type == gguf::TensorType::BF16)) {
        return detail::dotRowScalarFloat(src, type, vec, cols);
    }
    return detail::dotRowScalarQuant(src, type, vec, cols);
}

std::expected<void, ErrorCode> CpuBackend::hcUpCombineQ80(const HcUpCombineQ80Params& params) noexcept
{
    if (detail::anyZero({ params.hcCount, params.hiddenDim, params.loDim, params.batch })
        || ((params.loDim % gguf::q80BlockElements) != 0)) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    if (params.loDim > std::numeric_limits<std::size_t>::max() - params.hcCount) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const std::optional<std::size_t> hcElems = detail::checkedMul(params.hcCount, params.hiddenDim);
    const std::optional<std::size_t> rowBytes
        = detail::checkedMul(params.loDim / gguf::q80BlockElements, gguf::q80BlockBytes);
    const std::optional<std::size_t> wBytes
        = (hcElems.has_value() && rowBytes.has_value()) ? detail::checkedMul(*hcElems, *rowBytes) : std::nullopt;
    const std::optional<std::size_t> dBytes = detail::floatBytesMul(params.batch, params.hiddenDim);
    const std::optional<std::size_t> rBytes = hcElems ? detail::floatBytesMul(params.batch, *hcElems) : std::nullopt;
    const std::optional<std::size_t> lBytes = detail::floatBytesMul(params.batch, params.loDim + params.hcCount);
    if (!detail::allPresent(wBytes, dBytes, rBytes, lBytes)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes dB         = requireMutable(params.dst, *dBytes);
    const detail::ConstBufRes rB       = requireConst(params.resHc, *rBytes);
    const detail::ConstBufRes wB       = requireConst(params.upWeightsQ80, *wBytes);
    const detail::MutBufRes lB         = requireMutable(params.loInjectInOut, *lBytes);
    const std::optional<ErrorCode> err = detail::firstError(dB, rB, wB, lB);
    if (err) {
        return std::unexpected(*err);
    }
    return runHcUpCombineQ80({ static_cast<float*>(static_cast<void*>((*dB)->data())),
                                 static_cast<const float*>(static_cast<const void*>((*rB)->data())), (*wB)->data(),
                                 static_cast<float*>(static_cast<void*>((*lB)->data())) },
        params);
}

std::expected<void, ErrorCode> CpuBackend::moeMatVec(const MoeMatVecParams& params) noexcept
{
    if (detail::anyZero({ params.rows, params.cols, params.activeCount })) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    const std::optional<detail::QuantBlockGeom> geom = detail::quantBlockGeom(params.weightType);
    if (!geom) {
        return std::unexpected(ErrorCode::NotSupported);
    }
    if ((params.cols % geom->elems) != 0) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    const std::size_t groupSize
        = (params.xGroupSize > 0) ? params.xGroupSize : (params.xStrided ? 1 : params.activeCount);
    const std::size_t xTokens                = ceilDiv(params.activeCount, groupSize);
    const std::size_t rowBytes               = (params.cols / geom->elems) * geom->bytes;
    const std::optional<std::size_t> dBytes  = detail::floatBytesMul(params.activeCount, params.rows);
    const std::optional<std::size_t> xBytes  = detail::floatBytesMul(xTokens, params.cols);
    const std::optional<std::size_t> idBytes = detail::checkedMul(params.activeCount, sizeof(std::uint32_t));
    const std::optional<std::size_t> eBytes  = detail::checkedMul(params.rows, rowBytes);
    if (!detail::allPresent(dBytes, xBytes, idBytes, eBytes)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes dB         = requireMutable(params.dst, *dBytes);
    const detail::ConstBufRes wB       = requireConst(params.weights, *eBytes);
    const detail::ConstBufRes xB       = requireConst(params.x, *xBytes);
    const detail::ConstBufRes iB       = requireConst(params.expertIds, *idBytes);
    const std::optional<ErrorCode> err = detail::firstError(dB, wB, xB, iB);
    if (err) {
        return std::unexpected(*err);
    }
    auto* outP                    = static_cast<float*>(static_cast<void*>((*dB)->data()));
    const auto* xP                = static_cast<const float*>(static_cast<const void*>((*xB)->data()));
    const auto* idsP              = static_cast<const std::uint32_t*>(static_cast<const void*>((*iB)->data()));
    const std::size_t expertBytes = *eBytes;
    const std::size_t maxExperts  = (*wB)->size() / expertBytes;
    for (std::size_t k = 0; k < params.activeCount; ++k) {
        const std::size_t e = idsP[k];
        if (e >= maxExperts) {
            return std::unexpected(ErrorCode::OutOfBounds);
        }
        const std::byte* eBase = (*wB)->data() + e * expertBytes;
        const float* xSlice    = xP + (k / groupSize) * params.cols;
        float* oSlice          = outP + k * params.rows;
        for (std::size_t r = 0; r < params.rows; ++r) {
            oSlice[r] = dotQuantizedRow(eBase + r * rowBytes, params.weightType, xSlice, params.cols);
        }
    }
    return {};
}

namespace {

/// @brief Context for executing fused gate/up SiLU-gated multiplication over active experts.
/// @satisfies COMP-002-05
struct MoeFusedSwiGluCtx {
    float* outP { nullptr }; ///< Output buffer pointer.
    const std::byte* gateData { nullptr }; ///< Quantised gate weight table pointer.
    const std::byte* upData { nullptr }; ///< Quantised up weight table pointer.
    std::size_t minWeightBytes { 0 }; ///< Minimum byte size across gate and up weight tables.
    const float* xP { nullptr }; ///< Input activation matrix pointer.
    const std::uint32_t* idsP { nullptr }; ///< Active expert identifier array pointer.
    std::size_t rows { 0 }; ///< Output rows per expert.
    std::size_t cols { 0 }; ///< Input columns per expert.
    std::size_t rowBytes { 0 }; ///< Byte stride per quantised weight row.
    std::size_t activeCount { 0 }; ///< Number of active `(token, expert)` pairs.
    std::size_t effTopK { 1 }; ///< Effective experts per token.
    gguf::TensorType weightType { gguf::TensorType::F32 }; ///< Quantised weight tensor type.
};

/// @brief Runs fused SwiGLU projections for all active experts in a mixture-of-experts batch.
/// @param[in] c Fused SwiGLU execution context.
/// @return Empty expected on success, or `OutOfBounds` when an expert index exceeds table bounds.
/// @throws None (noexcept).
/// @satisfies COMP-002-05
[[nodiscard]] std::expected<void, ErrorCode> runMoeFusedSwiGlu(const MoeFusedSwiGluCtx& c) noexcept
{
    const std::optional<std::size_t> expertBytesOpt = detail::checkedMul(c.rows, c.rowBytes);
    if (!expertBytesOpt || (*expertBytesOpt == 0U)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const std::size_t expertBytes = *expertBytesOpt;
    for (std::size_t k = 0; k < c.activeCount; ++k) {
        const std::size_t e = c.idsP[k];
        if (e >= (c.minWeightBytes / expertBytes)) {
            return std::unexpected(ErrorCode::OutOfBounds);
        }
        const float* xSlice = c.xP + (k / c.effTopK) * c.cols;
        float* oSlice       = c.outP + k * c.rows;
        for (std::size_t r = 0; r < c.rows; ++r) {
            const float g
                = dotQuantizedRow(c.gateData + e * expertBytes + r * c.rowBytes, c.weightType, xSlice, c.cols);
            const float u = dotQuantizedRow(c.upData + e * expertBytes + r * c.rowBytes, c.weightType, xSlice, c.cols);
            oSlice[r]     = (g / (1.0F + std::exp(-g))) * u;
        }
    }
    return {};
}

} // namespace

std::expected<void, ErrorCode> CpuBackend::moeFusedSwiGlu(const MoeFusedSwiGluParams& params) noexcept
{
    if (detail::anyZero({ params.rows, params.cols, params.activeCount })) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    const std::optional<detail::QuantBlockGeom> geom = detail::quantBlockGeom(params.weightType);
    if (!geom) {
        return std::unexpected(ErrorCode::NotSupported);
    }
    if ((params.cols % geom->elems) != 0) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    const std::size_t rowBytes               = (params.cols / geom->elems) * geom->bytes;
    const std::size_t effTopK                = (params.topK > 0) ? params.topK : params.activeCount;
    const std::size_t xTokens                = ceilDiv(params.activeCount, effTopK);
    const std::optional<std::size_t> dBytes  = detail::floatBytesMul(params.activeCount, params.rows);
    const std::optional<std::size_t> xBytes  = detail::floatBytesMul(xTokens, params.cols);
    const std::optional<std::size_t> idBytes = detail::checkedMul(params.activeCount, sizeof(std::uint32_t));
    if (!detail::allPresent(dBytes, xBytes, idBytes)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes dB         = requireMutable(params.dst, *dBytes);
    const detail::ConstBufRes gB       = requireConst(params.gateWeights, 1);
    const detail::ConstBufRes uB       = requireConst(params.upWeights, 1);
    const detail::ConstBufRes xB       = requireConst(params.x, *xBytes);
    const detail::ConstBufRes iB       = requireConst(params.expertIds, *idBytes);
    const std::optional<ErrorCode> err = detail::firstError(dB, gB, uB, xB, iB);
    if (err) {
        return std::unexpected(*err);
    }
    const MoeFusedSwiGluCtx ctx { static_cast<float*>(static_cast<void*>((*dB)->data())), (*gB)->data(), (*uB)->data(),
        std::min((*gB)->size(), (*uB)->size()), static_cast<const float*>(static_cast<const void*>((*xB)->data())),
        static_cast<const std::uint32_t*>(static_cast<const void*>((*iB)->data())), params.rows, params.cols, rowBytes,
        params.activeCount, effTopK, params.weightType };
    return runMoeFusedSwiGlu(ctx);
}

} // namespace compute
