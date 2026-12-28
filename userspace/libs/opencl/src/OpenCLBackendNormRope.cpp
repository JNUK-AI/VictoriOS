// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / OCL-001, OCL-002, OCL-003.
#include "OpenCLBackendInternal.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>

/// @brief OpenCL normalisation, top-K, embedding batch, and conversion dispatch.
namespace opencl {

namespace {

using detail::checkedMul;
using detail::floatBytes;

/// @brief Validates a positive finite epsilon parameter.
/// @param[in] eps RMSNorm epsilon.
/// @return `true` when `eps` is finite and strictly positive.
/// @throws None (noexcept).
/// @satisfies OCL-003-13
[[nodiscard]] bool validEps(float eps) noexcept
{
    return std::isfinite(eps) && (eps > 0.0F);
}

/// @brief Computes overflow-checked quantised embedding table size in bytes.
/// @param[in] vocabSize Vocabulary row count.
/// @param[in] cols Embedding width (multiple of 256).
/// @param[in] blockBytes Byte size of one 256-element quantisation block.
/// @return Byte count, or `std::nullopt` on overflow.
/// @throws None (noexcept).
/// @satisfies OCL-003-13
[[nodiscard]] std::optional<std::size_t> quantTableBytes(
    std::size_t vocabSize, std::size_t cols, std::size_t blockBytes) noexcept
{
    const std::optional<std::size_t> blocks = checkedMul(vocabSize, cols / 256);
    if (!blocks)
        return std::nullopt;
    return checkedMul(*blocks, blockBytes);
}

/// @brief Computes overflow-checked float byte count for `a * b`.
/// @param[in] a First dimension.
/// @param[in] b Second dimension.
/// @return Byte count, or `std::nullopt` on overflow.
/// @throws None (noexcept).
/// @satisfies OCL-003-13
[[nodiscard]] std::optional<std::size_t> floatBytes2D(std::size_t a, std::size_t b) noexcept
{
    const std::optional<std::size_t> elems = checkedMul(a, b);
    if (!elems)
        return std::nullopt;
    return floatBytes(*elems);
}
/// @brief Checks whether three optional byte sizes all hold values.
/// @param[in] a First optional byte count.
/// @param[in] b Second optional byte count.
/// @param[in] c Third optional byte count.
/// @return `true` when all three optionals hold values.
/// @throws None (noexcept).
/// @satisfies OCL-003-13
[[nodiscard]] bool allSizesPresent(
    std::optional<std::size_t> a, std::optional<std::size_t> b, std::optional<std::size_t> c) noexcept
{
    return a.has_value() && b.has_value() && c.has_value();
}

/// @brief Holds resolved buffers and dimensions for a batched quantised embedding lookup.
/// @satisfies OCL-003-13
struct QuantEmbBatchArgs {
    ClMem dst { nullptr }; ///< Destination float buffer handle.
    ClMem weights { nullptr }; ///< Quantised embedding table handle.
    ClMem tokenIds { nullptr }; ///< Input token ID buffer handle.
    std::size_t cols { 0 }; ///< Embedding width.
    std::size_t batch { 0 }; ///< Batch size.
};
/// @brief Dispatches a batched quantised embedding lookup kernel.
/// @param[in] api Resolved OpenCL API table.
/// @param[in] queue Active command queue.
/// @param[in] kernel Compiled batched quantised embedding kernel.
/// @param[in] args Resolved buffers and dimensions.
/// @return Empty expected on success, or `compute::ErrorCode::BackendFailure`.
/// @throws None (noexcept).
/// @satisfies OCL-003-13
[[nodiscard]] std::expected<void, compute::ErrorCode> dispatchQuantEmbeddingBatch(
    const ApiTable& api, ClCommandQueue queue, ClKernel kernel, const QuantEmbBatchArgs& args) noexcept
{
    if (!detail::setArgs(api, kernel, 0, args.dst, args.weights, args.tokenIds, static_cast<ClUInt>(args.cols)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    const std::size_t global[2] { (args.cols / 256) * 32, args.batch };
    const std::size_t local[2] { 32, 1 };
    if (api.enqueueNDRangeKernel(queue, kernel, 2, nullptr, global, local, 0, nullptr, nullptr) != clSuccess)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return {};
}
/// @brief Validates non-zero top-K selection dimensions.
/// @param[in] count Input logit count.
/// @param[in] k Requested top-K count.
/// @return `true` when `count` and `k` are valid.
/// @throws None (noexcept).
/// @satisfies OCL-003-13
[[nodiscard]] bool validTopKShape(std::size_t count, std::size_t k) noexcept
{
    return (count != 0) && (k != 0) && (k <= 256) && (k <= count);
}
/// @brief Validates repetition and presence penalty scalars.
/// @param[in] repetitionPenalty Multiplicative repetition penalty (`> 0`).
/// @param[in] presencePenalty Additive presence penalty (finite).
/// @return `true` when both penalty parameters are valid.
/// @throws None (noexcept).
/// @satisfies OCL-003-13
[[nodiscard]] bool validPenaltyScalars(float repetitionPenalty, float presencePenalty) noexcept
{
    return validEps(repetitionPenalty) && std::isfinite(presencePenalty);
}

} // namespace

std::expected<void, compute::ErrorCode> OpenCLBackend::argmax(
    compute::BufferId outVal, compute::BufferId outIdx, compute::BufferId x, std::size_t count) noexcept
{
    if (count == 0)
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> xBytes = floatBytes(count);
    if (!xBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem vBuf = nullptr;
    ClMem iBuf = nullptr;
    ClMem xBuf = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers(
            { { outVal, sizeof(float), &vBuf }, { outIdx, sizeof(ClUInt), &iBuf }, { x, *xBytes, &xBuf } });
        !ok)
        return ok;
    const ApiTable& api        = m_lib.api();
    constexpr ClUInt numGroups = 64;
    if (!detail::setArgs(api, m_kArgmaxStage1, 0, m_argmaxVals, m_argmaxIds, xBuf, static_cast<ClUInt>(count)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    const std::expected<void, compute::ErrorCode> ok = launch1DWithLocal(m_kArgmaxStage1, numGroups * 256, 256);
    if (!ok)
        return ok;
    if (!detail::setArgs(api, m_kArgmaxStage2, 0, vBuf, iBuf, m_argmaxVals, m_argmaxIds, numGroups))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1DWithLocal(m_kArgmaxStage2, 64, 64);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::filterLogitsAbove(
    const compute::FilterLogitsAboveParams& params) noexcept
{
    if ((params.count == 0) || (params.maxOut == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    if (!std::isfinite(params.margin) || (params.margin < 0.0F))
        return std::unexpected(compute::ErrorCode::InvalidParameter);
    const std::optional<std::size_t> xBytes  = floatBytes(params.count);
    const std::optional<std::size_t> ovBytes = floatBytes(params.maxOut);
    const std::optional<std::size_t> oiBytes = checkedMul(params.maxOut, sizeof(ClUInt));
    if (!xBytes || !ovBytes || !oiBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem b[5] {};
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.outVals, *ovBytes, &b[0] },
            { params.outIds, *oiBytes, &b[1] }, { params.outCount, sizeof(ClUInt), &b[2] },
            { params.x, *xBytes, &b[3] }, { params.maxValBuf, sizeof(float), &b[4] } });
        !ok)
        return ok;
    const ApiTable& api = m_lib.api();
    const ClUInt zero   = 0;
    if (api.enqueueWriteBuffer(m_queue, b[2], clTrue, 0, sizeof(zero), &zero, 0, nullptr, nullptr) != clSuccess)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    if (!detail::setArgs(api, m_kFilterLogits, 0, b[0], b[1], b[2], b[3], b[4], static_cast<ClUInt>(params.count),
            params.margin, static_cast<ClUInt>(params.maxOut)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1D(m_kFilterLogits, params.count);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::applyTokenPenalties(
    const compute::ApplyTokenPenaltiesParams& params) noexcept
{
    if (params.vocabCount == 0)
        return std::unexpected(compute::ErrorCode::InvalidShape);
    if (!validPenaltyScalars(params.repetitionPenalty, params.presencePenalty))
        return std::unexpected(compute::ErrorCode::InvalidParameter);
    const std::optional<std::size_t> lBytes = floatBytes(params.vocabCount);
    if (!lBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem lBuf                                       = nullptr;
    const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.logits, *lBytes, &lBuf } });
    if (!ok)
        return ok;
    if (params.seenCount == 0)
        return {};
    const std::optional<std::size_t> sBytes = checkedMul(params.seenCount, sizeof(ClUInt));
    if (!sBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem sBuf                                           = nullptr;
    const std::expected<void, compute::ErrorCode> seenOk = requireBuffers({ { params.seenIds, *sBytes, &sBuf } });
    if (!seenOk)
        return seenOk;
    const bool applyRep = std::abs(params.repetitionPenalty - 1.0F) > 1e-6F;
    if (!applyRep && (std::abs(params.presencePenalty) <= 0.0F))
        return {};
    const ClUInt applyRepU = applyRep ? 1U : 0U;
    if (!detail::setArgs(m_lib.api(), m_kApplyTokenPenalties, 0, lBuf, static_cast<ClUInt>(params.vocabCount), sBuf,
            static_cast<ClUInt>(params.seenCount), params.repetitionPenalty, params.presencePenalty, applyRepU,
            static_cast<ClUInt>(params.tokenOffset)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1D(m_kApplyTokenPenalties, params.seenCount);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::topKSelect(
    compute::BufferId outVals, compute::BufferId outIds, compute::BufferId x, std::size_t count, std::size_t k) noexcept
{
    if (!validTopKShape(count, k))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> xBytes  = floatBytes(count);
    const std::optional<std::size_t> ovBytes = floatBytes(k);
    const std::optional<std::size_t> oiBytes = checkedMul(k, sizeof(ClUInt));
    if (!allSizesPresent(xBytes, ovBytes, oiBytes))
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem ovBuf = nullptr;
    ClMem oiBuf = nullptr;
    ClMem xBuf  = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { outVals, *ovBytes, &ovBuf }, { outIds, *oiBytes, &oiBuf }, { x, *xBytes, &xBuf } });
        !ok)
        return ok;
    const ApiTable& api    = m_lib.api();
    const ClUInt c         = static_cast<ClUInt>(count);
    const ClUInt ku        = static_cast<ClUInt>(k);
    const ClUInt numGroups = std::clamp<ClUInt>(static_cast<ClUInt>((count + 511U) / 512U), 1U, 64U);
    if (numGroups == 1U) {
        if (!detail::setArgs(api, m_kTopKStage1, 0, ovBuf, oiBuf, xBuf, c, ku))
            return std::unexpected(compute::ErrorCode::BackendFailure);
        return launch1DWithLocal(m_kTopKStage1, 256, 256);
    }
    if (!detail::setArgs(api, m_kTopKStage1, 0, m_topKStage1Vals, m_topKStage1Ids, xBuf, c, ku))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    if (const std::expected<void, compute::ErrorCode> ok
        = launch1DWithLocal(m_kTopKStage1, static_cast<std::size_t>(numGroups) * 256U, 256);
        !ok)
        return ok;
    if (!detail::setArgs(api, m_kTopKStage2, 0, ovBuf, oiBuf, m_topKStage1Vals, m_topKStage1Ids, numGroups * ku, ku))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1DWithLocal(m_kTopKStage2, 256, 256);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::argmaxBatch(const compute::ArgmaxBatchParams& params) noexcept
{
    if ((params.vocabSize == 0) || (params.batch == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> xBytes  = floatBytes2D(params.batch, params.vocabSize);
    const std::optional<std::size_t> ovBytes = floatBytes(params.batch);
    const std::optional<std::size_t> oiBytes = checkedMul(params.batch, sizeof(ClUInt));
    if (!allSizesPresent(xBytes, ovBytes, oiBytes))
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem vBuf = nullptr;
    ClMem iBuf = nullptr;
    ClMem xBuf = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers(
            { { params.outVals, *ovBytes, &vBuf }, { params.outIds, *oiBytes, &iBuf }, { params.x, *xBytes, &xBuf } });
        !ok)
        return ok;
    const ApiTable& api        = m_lib.api();
    constexpr ClUInt numGroups = 64U;
    const ClUInt count         = static_cast<ClUInt>(params.vocabSize);
    for (std::size_t off = 0; off < params.batch; off += 8U) {
        const std::size_t chunk = std::min<std::size_t>(8U, params.batch - off);
        const ClUInt slotOff    = static_cast<ClUInt>(off);
        if (!detail::setArgs(api, m_kArgmaxBatchStage1, 0, m_argmaxVals, m_argmaxIds, xBuf, count, slotOff))
            return std::unexpected(compute::ErrorCode::BackendFailure);
        if (const std::expected<void, compute::ErrorCode> ok
            = launch2DWithLocal(m_kArgmaxBatchStage1, static_cast<std::size_t>(numGroups) * 256U, chunk, 256, 1);
            !ok)
            return ok;
        if (!detail::setArgs(api, m_kArgmaxBatchStage2, 0, vBuf, iBuf, m_argmaxVals, m_argmaxIds, numGroups, slotOff))
            return std::unexpected(compute::ErrorCode::BackendFailure);
        if (const std::expected<void, compute::ErrorCode> ok
            = launch2DWithLocal(m_kArgmaxBatchStage2, 64, chunk, 64, 1);
            !ok)
            return ok;
    }
    return {};
}

std::expected<void, compute::ErrorCode> OpenCLBackend::topKSelectBatch(
    const compute::TopKSelectBatchParams& params) noexcept
{
    if (!validTopKShape(params.vocabSize, params.k) || (params.batch == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> xBytes  = floatBytes2D(params.batch, params.vocabSize);
    const std::optional<std::size_t> ovBytes = floatBytes2D(params.batch, params.k);
    const std::optional<std::size_t> bk      = checkedMul(params.batch, params.k);
    const std::optional<std::size_t> oiBytes = bk ? checkedMul(*bk, sizeof(ClUInt)) : std::nullopt;
    if (!allSizesPresent(xBytes, ovBytes, oiBytes))
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem ovBuf = nullptr;
    ClMem oiBuf = nullptr;
    ClMem xBuf  = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.outVals, *ovBytes, &ovBuf },
            { params.outIds, *oiBytes, &oiBuf }, { params.x, *xBytes, &xBuf } });
        !ok)
        return ok;
    const ApiTable& api    = m_lib.api();
    const ClUInt c         = static_cast<ClUInt>(params.vocabSize);
    const ClUInt ku        = static_cast<ClUInt>(params.k);
    const ClUInt numGroups = std::clamp<ClUInt>(static_cast<ClUInt>((params.vocabSize + 511U) / 512U), 1U, 64U);
    for (std::size_t off = 0; off < params.batch; off += 8U) {
        const std::size_t chunk = std::min<std::size_t>(8U, params.batch - off);
        const ClUInt slotOff    = static_cast<ClUInt>(off);
        if (!detail::setArgs(api, m_kTopKBatchStage1, 0, m_topKStage1Vals, m_topKStage1Ids, xBuf, c, ku, slotOff))
            return std::unexpected(compute::ErrorCode::BackendFailure);
        if (const std::expected<void, compute::ErrorCode> ok
            = launch2DWithLocal(m_kTopKBatchStage1, static_cast<std::size_t>(numGroups) * 256U, chunk, 256, 1);
            !ok)
            return ok;
        if (!detail::setArgs(api, m_kTopKBatchStage2, 0, ovBuf, oiBuf, m_topKStage1Vals, m_topKStage1Ids,
                numGroups * ku, ku, slotOff))
            return std::unexpected(compute::ErrorCode::BackendFailure);
        if (const std::expected<void, compute::ErrorCode> ok
            = launch2DWithLocal(m_kTopKBatchStage2, 256, chunk, 256, 1);
            !ok)
            return ok;
    }
    return {};
}

std::expected<void, compute::ErrorCode> OpenCLBackend::embeddingLookupBatchF32(
    const compute::EmbeddingBatchParams& params) noexcept
{
    if ((params.vocabSize == 0) || (params.cols == 0) || (params.batch == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> dstElems = checkedMul(params.batch, params.cols);
    const std::optional<std::size_t> dBytes   = dstElems ? floatBytes(*dstElems) : std::nullopt;
    const std::optional<std::size_t> wBytes   = floatBytes2D(params.vocabSize, params.cols);
    const std::optional<std::size_t> tBytes   = checkedMul(params.batch, sizeof(ClUInt));
    if (!dBytes || !wBytes || !tBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem dBuf = nullptr;
    ClMem wBuf = nullptr;
    ClMem tBuf = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.dst, *dBytes, &dBuf },
            { params.weights, *wBytes, &wBuf }, { params.tokenIds, *tBytes, &tBuf } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kEmbBatchF32, 0, dBuf, wBuf, tBuf, static_cast<ClUInt>(params.cols),
            static_cast<ClUInt>(params.batch)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1D(m_kEmbBatchF32, *dstElems);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::embeddingLookupBatchQ4K(
    const compute::EmbeddingBatchParams& params) noexcept
{
    if ((params.vocabSize == 0) || (params.cols == 0) || (params.batch == 0) || ((params.cols % 256) != 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> wBytes = quantTableBytes(params.vocabSize, params.cols, 144);
    const std::optional<std::size_t> dBytes = floatBytes2D(params.batch, params.cols);
    const std::optional<std::size_t> tBytes = checkedMul(params.batch, sizeof(ClUInt));
    if (!wBytes || !dBytes || !tBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem dBuf = nullptr;
    ClMem wBuf = nullptr;
    ClMem tBuf = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.dst, *dBytes, &dBuf },
            { params.weights, *wBytes, &wBuf }, { params.tokenIds, *tBytes, &tBuf } });
        !ok)
        return ok;
    return dispatchQuantEmbeddingBatch(
        m_lib.api(), m_queue, m_kEmbBatchQ4K, { dBuf, wBuf, tBuf, params.cols, params.batch });
}

std::expected<void, compute::ErrorCode> OpenCLBackend::embeddingLookupBatchQ5K(
    const compute::EmbeddingBatchParams& params) noexcept
{
    if ((params.vocabSize == 0) || (params.cols == 0) || (params.batch == 0) || ((params.cols % 256) != 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> wBytes = quantTableBytes(params.vocabSize, params.cols, 176);
    const std::optional<std::size_t> dBytes = floatBytes2D(params.batch, params.cols);
    const std::optional<std::size_t> tBytes = checkedMul(params.batch, sizeof(ClUInt));
    if (!wBytes || !dBytes || !tBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem dBuf = nullptr;
    ClMem wBuf = nullptr;
    ClMem tBuf = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.dst, *dBytes, &dBuf },
            { params.weights, *wBytes, &wBuf }, { params.tokenIds, *tBytes, &tBuf } });
        !ok)
        return ok;
    return dispatchQuantEmbeddingBatch(
        m_lib.api(), m_queue, m_kEmbBatchQ5K, { dBuf, wBuf, tBuf, params.cols, params.batch });
}

std::expected<void, compute::ErrorCode> OpenCLBackend::embeddingLookupBatchQ6K(
    const compute::EmbeddingBatchParams& params) noexcept
{
    if ((params.vocabSize == 0) || (params.cols == 0) || (params.batch == 0) || ((params.cols % 256) != 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> wBytes = quantTableBytes(params.vocabSize, params.cols, 210);
    const std::optional<std::size_t> dBytes = floatBytes2D(params.batch, params.cols);
    const std::optional<std::size_t> tBytes = checkedMul(params.batch, sizeof(ClUInt));
    if (!wBytes || !dBytes || !tBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem dBuf = nullptr;
    ClMem wBuf = nullptr;
    ClMem tBuf = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.dst, *dBytes, &dBuf },
            { params.weights, *wBytes, &wBuf }, { params.tokenIds, *tBytes, &tBuf } });
        !ok)
        return ok;
    return dispatchQuantEmbeddingBatch(
        m_lib.api(), m_queue, m_kEmbBatchQ6K, { dBuf, wBuf, tBuf, params.cols, params.batch });
}

std::expected<void, compute::ErrorCode> OpenCLBackend::rmsNormBatch(const compute::RmsNormBatchParams& params) noexcept
{
    if ((params.count == 0) || (params.batch == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    if (!validEps(params.eps))
        return std::unexpected(compute::ErrorCode::InvalidParameter);
    const std::optional<std::size_t> totalBytes = floatBytes2D(params.batch, params.count);
    const std::optional<std::size_t> wBytes     = floatBytes(params.count);
    if (!totalBytes || !wBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem dBuf = nullptr;
    ClMem xBuf = nullptr;
    ClMem wBuf = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.dst, *totalBytes, &dBuf },
            { params.x, *totalBytes, &xBuf }, { params.weight, *wBytes, &wBuf } });
        !ok)
        return ok;
    if (!detail::setArgs(
            m_lib.api(), m_kRmsNormBatch, 0, dBuf, xBuf, wBuf, static_cast<ClUInt>(params.count), params.eps))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1DWithLocal(m_kRmsNormBatch, params.batch * 256, 256);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::addRmsNormBatch(
    const compute::AddRmsNormBatchParams& params) noexcept
{
    if ((params.count == 0) || (params.batch == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    if (!validEps(params.eps))
        return std::unexpected(compute::ErrorCode::InvalidParameter);
    const std::optional<std::size_t> totalBytes = floatBytes2D(params.batch, params.count);
    const std::optional<std::size_t> wBytes     = floatBytes(params.count);
    if (!totalBytes || !wBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem b[4] {};
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.normOut, *totalBytes, &b[0] }, { params.xInOut, *totalBytes, &b[1] },
            { params.residual, *totalBytes, &b[2] }, { params.weight, *wBytes, &b[3] } });
        !ok)
        return ok;
    if (!detail::setArgs(
            m_lib.api(), m_kAddRmsNormBatch, 0, b[0], b[1], b[2], b[3], static_cast<ClUInt>(params.count), params.eps))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1DWithLocal(m_kAddRmsNormBatch, params.batch * 256, 256);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::groupedRmsNorm(
    const compute::GroupedRmsNormParams& params) noexcept
{
    if ((params.groups == 0) || (params.groupSize == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    if (!validEps(params.eps))
        return std::unexpected(compute::ErrorCode::InvalidParameter);
    const std::size_t wrapGroups = (params.weightGroups > 0) ? params.weightGroups : params.groups;
    const std::size_t bytes      = params.groups * params.groupSize * sizeof(float);
    const std::size_t wBytes
        = (params.weightBroadcast ? params.groupSize : (wrapGroups * params.groupSize)) * sizeof(float);
    ClMem dB = nullptr;
    ClMem xB = nullptr;
    ClMem wB = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.dst, bytes, &dB }, { params.x, bytes, &xB }, { params.weight, wBytes, &wB } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kGroupedRmsNorm, 0, dB, xB, wB, static_cast<ClUInt>(params.groupSize),
            params.weightBroadcast ? ClUInt { 1U } : ClUInt { 0U }, static_cast<ClUInt>(wrapGroups), params.eps))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1DWithLocal(m_kGroupedRmsNorm, params.groups * 128, 128);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::hcActivateLo(compute::BufferId loInject, std::size_t loDim,
    std::size_t hcCount, std::size_t batch, compute::BufferId loOnlyDst) noexcept
{
    if ((loDim == 0) || (hcCount == 0) || (batch == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::size_t total = batch * (loDim + hcCount);
    ClMem buf               = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { loInject, total * sizeof(float), &buf } });
        !ok)
        return ok;
    ClMem loOnlyMem    = buf;
    ClUInt writeLoOnly = 0U;
    if (loOnlyDst != compute::invalidBufferId) {
        if (const std::expected<void, compute::ErrorCode> ok
            = requireBuffers({ { loOnlyDst, batch * loDim * sizeof(float), &loOnlyMem } });
            !ok)
            return ok;
        writeLoOnly = 1U;
    }
    if (!detail::setArgs(m_lib.api(), m_kHcActivateLo, 0, buf, loOnlyMem, static_cast<ClUInt>(loDim),
            static_cast<ClUInt>(hcCount), static_cast<ClUInt>(batch), writeLoOnly))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1D(m_kHcActivateLo, total);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::hcCombineStreams(
    const compute::HcCombineStreamsParams& params) noexcept
{
    if ((params.hcCount == 0) || (params.hiddenDim == 0) || (params.batch == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::size_t hcBytes = params.batch * params.hcCount * params.hiddenDim * sizeof(float);
    const std::size_t hBytes  = params.batch * params.hiddenDim * sizeof(float);
    ClMem mB                  = nullptr;
    ClMem xB                  = nullptr;
    ClMem gB                  = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers(
            { { params.mixedOut, hBytes, &mB }, { params.xn, hcBytes, &xB }, { params.gate, hcBytes, &gB } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kHcCombineStreams, 0, mB, xB, gB, static_cast<ClUInt>(params.hcCount),
            static_cast<ClUInt>(params.hiddenDim), static_cast<ClUInt>(params.batch)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1D(m_kHcCombineStreams, params.batch * params.hiddenDim);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::hcResidualInject(
    const compute::HcResidualInjectParams& params) noexcept
{
    if ((params.hcCount == 0) || (params.hiddenDim == 0) || (params.batch == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::size_t total = params.batch * params.hcCount * params.hiddenDim;
    ClMem rB                = nullptr;
    ClMem bB                = nullptr;
    ClMem lB                = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.resHc, total * sizeof(float), &rB },
            { params.blockOut, params.batch * params.hiddenDim * sizeof(float), &bB },
            { params.loInject, params.batch * (params.loDim + params.hcCount) * sizeof(float), &lB } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kHcResidualInject, 0, rB, bB, lB, static_cast<ClUInt>(params.loDim),
            static_cast<ClUInt>(params.hcCount), static_cast<ClUInt>(params.hiddenDim),
            static_cast<ClUInt>(params.batch)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1D(m_kHcResidualInject, total);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::hcResidualInjectAndNorm(
    const compute::HcResidualInjectAndNormParams& params) noexcept
{
    if ((params.hcCount == 0) || (params.hiddenDim == 0) || (params.batch == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    if (!validEps(params.eps))
        return std::unexpected(compute::ErrorCode::InvalidParameter);
    const std::size_t groups = (params.weightGroups == 0) ? params.hcCount : params.weightGroups;
    const std::size_t total  = params.batch * params.hcCount * params.hiddenDim;
    const std::size_t wElems = params.weightBroadcast ? params.hiddenDim : (groups * params.hiddenDim);
    ClMem b[5] {};
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers(
            { { params.resHc, total * sizeof(float), &b[0] }, { params.normOut, total * sizeof(float), &b[1] },
                { params.blockOut, params.batch * params.hiddenDim * sizeof(float), &b[2] },
                { params.loInject, params.batch * (params.loDim + params.hcCount) * sizeof(float), &b[3] },
                { params.normWeight, wElems * sizeof(float), &b[4] } });
        !ok)
        return ok;
    if (!m_decodeBindings.residual.bind(m_lib.api(), m_kHcResidualInjectAndNorm, b[0], b[1], b[2], b[3], b[4],
            static_cast<ClUInt>(params.loDim), static_cast<ClUInt>(params.hcCount),
            static_cast<ClUInt>(params.hiddenDim), params.weightBroadcast ? ClUInt { 1U } : ClUInt { 0U }, params.eps,
            static_cast<ClUInt>(groups), static_cast<ClUInt>(params.batch)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1DWithLocal(m_kHcResidualInjectAndNorm, params.batch * params.hcCount * 128, 128);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::f32ToF16(
    compute::BufferId dstF16, compute::BufferId srcF32, std::size_t count) noexcept
{
    if (count == 0)
        return std::unexpected(compute::ErrorCode::InvalidShape);
    ClMem dB = nullptr;
    ClMem sB = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { dstF16, count * sizeof(std::uint16_t), &dB }, { srcF32, count * sizeof(float), &sB } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kF32ToF16, 0, dB, sB, static_cast<ClUInt>(count)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1D(m_kF32ToF16, count);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::f16ToF32(
    compute::BufferId dstF32, compute::BufferId srcF16, std::size_t count) noexcept
{
    if (count == 0)
        return std::unexpected(compute::ErrorCode::InvalidShape);
    ClMem dB = nullptr;
    ClMem sB = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { dstF32, count * sizeof(float), &dB }, { srcF16, count * sizeof(std::uint16_t), &sB } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kF16ToF32, 0, dB, sB, static_cast<ClUInt>(count)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1D(m_kF16ToF32, count);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::mtpConcatHc(const compute::MtpConcatHcParams& params) noexcept
{
    if ((params.hcCount == 0) || (params.hiddenDim == 0) || (params.batch == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> bHc    = checkedMul(params.batch, params.hcCount);
    const std::optional<std::size_t> hElems = bHc ? checkedMul(*bHc, params.hiddenDim) : std::nullopt;
    const std::optional<std::size_t> dElems = hElems ? checkedMul(*hElems, 2) : std::nullopt;
    const std::optional<std::size_t> eBytes = floatBytes2D(params.batch, params.hiddenDim);
    const std::optional<std::size_t> hBytes = hElems ? floatBytes(*hElems) : std::nullopt;
    const std::optional<std::size_t> dBytes = dElems ? floatBytes(*dElems) : std::nullopt;
    if (!allSizesPresent(eBytes, hBytes, dBytes))
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem dB = nullptr;
    ClMem eB = nullptr;
    ClMem hB = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers(
            { { params.dst, *dBytes, &dB }, { params.eNorm, *eBytes, &eB }, { params.hNorm, *hBytes, &hB } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kMtpConcatHc, 0, dB, eB, hB, static_cast<ClUInt>(params.hcCount),
            static_cast<ClUInt>(params.hiddenDim), static_cast<ClUInt>(params.batch)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1D(m_kMtpConcatHc, *dElems);
}

} // namespace opencl
