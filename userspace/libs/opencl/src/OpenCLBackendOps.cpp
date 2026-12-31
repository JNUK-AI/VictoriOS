// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / OCL-001, OCL-002, OCL-003.
#include "OpenCLBackendInternal.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>

namespace opencl {

using detail::checkedMul;
using detail::floatBytes;

namespace {

/// @brief Computes overflow-checked float byte count for `a * b`.
/// @param[in] a First dimension.
/// @param[in] b Second dimension.
/// @return Byte count, or `std::nullopt` on overflow.
/// @throws None (noexcept).
/// @satisfies OCL-003-08
[[nodiscard]] std::optional<std::size_t> floatBytes2D(std::size_t a, std::size_t b) noexcept
{
    const std::optional<std::size_t> elems = checkedMul(a, b);
    if (!elems)
        return std::nullopt;
    return floatBytes(*elems);
}

/// @brief Computes overflow-checked float byte count for `a * b * c`.
/// @param[in] a First dimension.
/// @param[in] b Second dimension.
/// @param[in] c Third dimension.
/// @return Byte count, or `std::nullopt` on overflow.
/// @throws None (noexcept).
/// @satisfies OCL-003-08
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

/// @brief Computes overflow-checked quantised embedding table size in bytes.
/// @param[in] vocabSize Vocabulary row count.
/// @param[in] cols Embedding width (multiple of 256).
/// @param[in] blockBytes Byte size of one 256-element quantisation block.
/// @return Byte count, or `std::nullopt` on overflow.
/// @throws None (noexcept).
/// @satisfies OCL-003-08
[[nodiscard]] std::optional<std::size_t> quantTableBytes(
    std::size_t vocabSize, std::size_t cols, std::size_t blockBytes) noexcept
{
    const std::optional<std::size_t> blocks = checkedMul(vocabSize, cols / 256);
    if (!blocks)
        return std::nullopt;
    return checkedMul(*blocks, blockBytes);
}

/// @brief Validates a positive finite epsilon parameter.
/// @param[in] eps RMSNorm epsilon.
/// @return `true` when `eps` is finite and strictly positive.
/// @throws None (noexcept).
/// @satisfies OCL-003-08
[[nodiscard]] bool validEps(float eps) noexcept
{
    return std::isfinite(eps) && (eps > 0.0F);
}

/// @brief Enqueues a 2D OpenCL kernel with `nullptr` local workgroup size.
/// @param[in] api Resolved OpenCL API table.
/// @param[in] queue Active command queue.
/// @param[in] kernel Compiled kernel handle.
/// @param[in] g0 Global size along dimension 0.
/// @param[in] g1 Global size along dimension 1.
/// @return Empty expected on success, or `compute::ErrorCode::BackendFailure`.
/// @throws None (noexcept).
/// @satisfies OCL-003-08
[[nodiscard]] std::expected<void, compute::ErrorCode> launch2DAuto(
    const ApiTable& api, ClCommandQueue queue, ClKernel kernel, std::size_t g0, std::size_t g1) noexcept
{
    const std::size_t global[2] { g0, g1 };
    if (api.enqueueNDRangeKernel(queue, kernel, 2, nullptr, global, nullptr, 0, nullptr, nullptr) != clSuccess)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return {};
}

/// @brief Enqueues a single-token quantised embedding lookup kernel.
/// @param[in] api Resolved OpenCL API table.
/// @param[in] queue Active command queue.
/// @param[in] kernel Quantised embedding kernel.
/// @param[in] dBuf Destination float buffer.
/// @param[in] wBuf Quantised weight table buffer.
/// @param[in] tokenId Token index.
/// @param[in] cols Embedding width (multiple of 256).
/// @return Empty expected on success, or `compute::ErrorCode::BackendFailure`.
/// @throws None (noexcept).
/// @satisfies OCL-003-08
struct QuantEmbArgs {
    ClMem dst { nullptr }; ///< Destination float buffer handle.
    ClMem weights { nullptr }; ///< Quantised embedding table handle.
    std::size_t tokenId { 0 }; ///< Vocabulary row index.
    std::size_t cols { 0 }; ///< Embedding width.
};

/// @brief Dispatches a single-token quantised embedding lookup kernel.
/// @param[in] api Resolved OpenCL API table.
/// @param[in] queue Active command queue.
/// @param[in] kernel Compiled quantised embedding kernel.
/// @param[in] args Resolved buffers and dimensions.
/// @return Empty expected on success, or `compute::ErrorCode::BackendFailure`.
/// @throws None (noexcept).
/// @satisfies OCL-003-08
[[nodiscard]] std::expected<void, compute::ErrorCode> dispatchQuantEmbedding(
    const ApiTable& api, ClCommandQueue queue, ClKernel kernel, const QuantEmbArgs& args) noexcept
{
    if (!detail::setArgs(
            api, kernel, 0, args.dst, args.weights, static_cast<ClUInt>(args.tokenId), static_cast<ClUInt>(args.cols)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    const std::size_t global = (args.cols / 256) * 32;
    const std::size_t local  = 32;
    if (api.enqueueNDRangeKernel(queue, kernel, 1, nullptr, &global, &local, 0, nullptr, nullptr) != clSuccess)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return {};
}

/// @brief Validates non-zero Q8_0 hyper-connection dimensions and `loDim` alignment.
/// @param[in] params Q8_0 hyper-connection parameters.
/// @return `true` when all shape constraints hold.
/// @throws None (noexcept).
/// @satisfies OCL-003-08
[[nodiscard]] bool validHcQ80Shape(const compute::HcUpCombineQ80Params& params) noexcept
{
    return (params.hcCount != 0) && (params.hiddenDim != 0) && (params.loDim != 0) && (params.batch != 0)
        && ((params.loDim % 32) == 0);
}

/// @brief Checks whether three optional byte sizes all hold values.
/// @param[in] a First optional byte count.
/// @param[in] b Second optional byte count.
/// @param[in] c Third optional byte count.
/// @return `true` when all three optionals hold values.
/// @throws None (noexcept).
/// @satisfies OCL-003-19
[[nodiscard]] bool allSizesPresent(
    std::optional<std::size_t> a, std::optional<std::size_t> b, std::optional<std::size_t> c) noexcept
{
    return a.has_value() && b.has_value() && c.has_value();
}

} // namespace

std::expected<void, compute::ErrorCode> OpenCLBackend::add(
    compute::BufferId dst, compute::BufferId a, compute::BufferId b, std::size_t count) noexcept
{
    if (count == 0)
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> bytes = floatBytes(count);
    if (!bytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem dBuf = nullptr;
    ClMem aBuf = nullptr;
    ClMem bBuf = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { dst, *bytes, &dBuf }, { a, *bytes, &aBuf }, { b, *bytes, &bBuf } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kAdd, 0, dBuf, aBuf, bBuf, static_cast<ClUInt>(count)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1D(m_kAdd, count);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::rmsNorm(
    compute::BufferId dst, compute::BufferId x, compute::BufferId weight, std::size_t count, float eps) noexcept
{
    if (count == 0)
        return std::unexpected(compute::ErrorCode::InvalidShape);
    if (!validEps(eps))
        return std::unexpected(compute::ErrorCode::InvalidParameter);
    const std::optional<std::size_t> bytes = floatBytes(count);
    if (!bytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem dBuf = nullptr;
    ClMem xBuf = nullptr;
    ClMem wBuf = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { dst, *bytes, &dBuf }, { x, *bytes, &xBuf }, { weight, *bytes, &wBuf } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kRmsNorm, 0, dBuf, xBuf, wBuf, static_cast<ClUInt>(count), eps))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1DWithLocal(m_kRmsNorm, 256, 256);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::siluMul(
    compute::BufferId dst, compute::BufferId gate, compute::BufferId up, std::size_t count) noexcept
{
    if (count == 0)
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> bytes = floatBytes(count);
    if (!bytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem dBuf = nullptr;
    ClMem gBuf = nullptr;
    ClMem uBuf = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { dst, *bytes, &dBuf }, { gate, *bytes, &gBuf }, { up, *bytes, &uBuf } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kSiluMul, 0, dBuf, gBuf, uBuf, static_cast<ClUInt>(count)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1D(m_kSiluMul, count);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::softmax(
    compute::BufferId dst, compute::BufferId x, std::size_t count) noexcept
{
    if (count == 0)
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> bytes = floatBytes(count);
    if (!bytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem dBuf = nullptr;
    ClMem xBuf = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { dst, *bytes, &dBuf }, { x, *bytes, &xBuf } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kSoftmax, 0, dBuf, xBuf, static_cast<ClUInt>(count)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1DWithLocal(m_kSoftmax, 64, 64);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::pleNormGate(const compute::PleNormGateParams& params) noexcept
{
    if ((params.hcCount == 0) || (params.hiddenDim == 0) || (params.batch == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::size_t hcBytes = params.batch * params.hcCount * params.hiddenDim * sizeof(float);
    const std::size_t vBytes  = params.batch * params.hiddenDim * sizeof(float);
    const std::size_t nBytes  = params.hcCount * params.hiddenDim * sizeof(float);
    ClMem b[6] {};
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.dstGated, hcBytes, &b[0] },
            { params.resHcQuery, hcBytes, &b[1] }, { params.keyBuf, hcBytes, &b[2] }, { params.valBuf, vBytes, &b[3] },
            { params.keyNorm, nBytes, &b[4] }, { params.queryNorm, nBytes, &b[5] } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kPleNormGate, 0, b[0], b[1], b[2], b[3], b[4], b[5],
            static_cast<ClUInt>(params.hcCount), static_cast<ClUInt>(params.hiddenDim), params.eps))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch2DWithLocal(m_kPleNormGate, params.hcCount * 256, params.batch, 256, 1);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::pleCircularConv1dAdd(
    const compute::PleCircularConv1dAddParams& params) noexcept
{
    if ((params.hcDim == 0) || (params.historyLen == 0) || (params.kernelSize == 0) || (params.batch == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::size_t vecBytes = params.batch * params.hcDim * sizeof(float);
    ClMem b[5] {};
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.resHc, vecBytes, &b[0] },
            { params.gatedVal, vecBytes, &b[1] }, { params.convIn, vecBytes, &b[2] },
            { params.convRing, params.historyLen * params.hcDim * sizeof(float), &b[3] },
            { params.convWeights, params.hcDim * params.kernelSize * sizeof(float), &b[4] } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kPleCircularConv1dAdd, 0, b[0], b[1], b[2], b[3], b[4],
            static_cast<ClUInt>(params.hcDim), static_cast<ClUInt>(params.historyLen),
            static_cast<ClUInt>(params.ringHead), static_cast<ClUInt>(params.kernelSize),
            static_cast<ClUInt>(params.dilation), static_cast<ClUInt>(params.batch)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1D(m_kPleCircularConv1dAdd, params.hcDim);
}

namespace {

/// @brief Validates dimensions and stride for `hcUpCombine` (`OCL-003-19`).
/// @param[in] params Hyper-connection combine parameters.
/// @return Empty expected on success, or `InvalidShape`/`InvalidSize`.
/// @throws None (noexcept).
/// @satisfies OCL-003-19
[[nodiscard]] std::expected<void, compute::ErrorCode> validateHcUpCombineParams(
    const compute::HcUpCombineParams& params) noexcept
{
    if ((params.hcCount == 0) || (params.hiddenDim == 0) || (params.loDim == 0) || (params.loStride < params.loDim)
        || (params.batch == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    if (!params.activateLoInPlace)
        return {};
    if (params.loDim > (std::numeric_limits<std::size_t>::max() - params.hcCount))
        return std::unexpected(compute::ErrorCode::InvalidSize);
    if (params.loStride < (params.loDim + params.hcCount))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    return {};
}

} // namespace

std::expected<void, compute::ErrorCode> OpenCLBackend::hcUpCombine(const compute::HcUpCombineParams& params) noexcept
{
    const std::expected<void, compute::ErrorCode> shapeOk = validateHcUpCombineParams(params);
    if (!shapeOk)
        return shapeOk;
    ClMem b[4] {};
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.dst, params.batch * params.hiddenDim * sizeof(float), &b[0] },
            { params.resHc, params.batch * params.hcCount * params.hiddenDim * sizeof(float), &b[1] },
            { params.upWeightsF16, params.hcCount * params.hiddenDim * params.loDim * sizeof(std::uint16_t), &b[2] },
            { params.loAct, params.batch * params.loStride * sizeof(float), &b[3] } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kHcUpCombine, 0, b[0], b[1], b[2], b[3], static_cast<ClUInt>(params.hcCount),
            static_cast<ClUInt>(params.hiddenDim), static_cast<ClUInt>(params.loDim),
            static_cast<ClUInt>(params.loStride), static_cast<ClUInt>(params.batch),
            static_cast<ClUInt>(params.activateLoInPlace ? 1U : 0U)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    if (m_hcUpCombineWave32)
        return launch2DWithLocal(m_kHcUpCombine, ((params.hiddenDim + 3U) / 4U) * 128U, params.batch, 128U, 1U);
    return launch2DAuto(m_lib.api(), m_queue, m_kHcUpCombine, params.hiddenDim, params.batch);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::hcUpCombineQ80(
    const compute::HcUpCombineQ80Params& params) noexcept
{
    if (!validHcQ80Shape(params))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    if (params.loDim > std::numeric_limits<std::size_t>::max() - params.hcCount)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    const std::optional<std::size_t> hcElems  = checkedMul(params.hcCount, params.hiddenDim);
    const std::optional<std::size_t> rowBytes = checkedMul(params.loDim / 32, 34);
    const std::optional<std::size_t> wBytes
        = (hcElems.has_value() && rowBytes.has_value()) ? checkedMul(*hcElems, *rowBytes) : std::nullopt;
    const std::optional<std::size_t> dBytes = floatBytes2D(params.batch, params.hiddenDim);
    const std::optional<std::size_t> rBytes = floatBytes3D(params.batch, params.hcCount, params.hiddenDim);
    const std::optional<std::size_t> lBytes = floatBytes2D(params.batch, params.loDim + params.hcCount);
    if (!wBytes || !allSizesPresent(dBytes, rBytes, lBytes))
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem b[4] {};
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.dst, *dBytes, &b[0] }, { params.resHc, *rBytes, &b[1] },
            { params.upWeightsQ80, *wBytes, &b[2] }, { params.loInjectInOut, *lBytes, &b[3] } });
        !ok)
        return ok;
    if (!m_decodeBindings.up.bind(m_lib.api(), m_kHcUpCombineQ80, b[0], b[1], b[2], b[3],
            static_cast<ClUInt>(params.hcCount), static_cast<ClUInt>(params.hiddenDim),
            static_cast<ClUInt>(params.loDim), static_cast<ClUInt>(params.batch)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch2DWithLocal(m_kHcUpCombineQ80, params.hiddenDim * 32, params.batch, 32, 1);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::hcStreamMean(compute::BufferId dst, compute::BufferId resHc,
    std::size_t hcCount, std::size_t hiddenDim, std::size_t batch) noexcept
{
    return hcStreamMeanStrided({ dst, resHc, hcCount, hiddenDim, hiddenDim, 0U, batch });
}

namespace {

/// @brief Computes overflow-checked destination byte size for `hcStreamMeanStrided`.
/// @param[in] params Strided stream-mean parameters.
/// @param[in] stride Resolved destination row stride in floats.
/// @return Required destination byte count, or `std::nullopt` on overflow.
/// @throws None (noexcept).
/// @satisfies OCL-003-19
[[nodiscard]] std::optional<std::size_t> hcStreamMeanDstBytes(
    const compute::HcStreamMeanStridedParams& params, std::size_t stride) noexcept
{
    const std::optional<std::size_t> rowSpan = checkedMul(params.batch - 1U, stride);
    const std::size_t tailElems              = params.dstOffset + params.hiddenDim;
    if (!rowSpan.has_value() || (*rowSpan > (std::numeric_limits<std::size_t>::max() - tailElems)))
        return std::nullopt;
    return floatBytes(*rowSpan + tailElems);
}

} // namespace

std::expected<void, compute::ErrorCode> OpenCLBackend::hcStreamMeanStrided(
    const compute::HcStreamMeanStridedParams& params) noexcept
{
    if ((params.hcCount == 0U) || (params.hiddenDim == 0U) || (params.batch == 0U))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::size_t stride = (params.dstStride != 0U) ? params.dstStride : params.hiddenDim;
    if ((params.dstOffset > stride) || (params.hiddenDim > (stride - params.dstOffset)))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> dBytes = hcStreamMeanDstBytes(params, stride);
    const std::optional<std::size_t> rBytes = floatBytes3D(params.batch, params.hcCount, params.hiddenDim);
    if (!dBytes || !rBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem dB = nullptr;
    ClMem rB = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.dst, *dBytes, &dB }, { params.resHc, *rBytes, &rB } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kHcStreamMean, 0, dB, rB, static_cast<ClUInt>(params.hcCount),
            static_cast<ClUInt>(params.hiddenDim), static_cast<ClUInt>(params.batch), static_cast<ClUInt>(stride),
            static_cast<ClUInt>(params.dstOffset)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1D(m_kHcStreamMean, params.batch * params.hiddenDim);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::dflash2DynamicConv(
    const compute::Dflash2DynamicConvParams& params) noexcept
{
    if ((params.hiddenDim == 0) || (params.blockSize == 0) || (params.kernelSize == 0) || (params.groupSize == 0)
        || ((params.hiddenDim % params.groupSize) != 0) || (params.side > 1))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::size_t nGroups = params.hiddenDim / params.groupSize;
    ClMem b[4] {};
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.dst, params.blockSize * params.hiddenDim * sizeof(float), &b[0] },
            { params.hidden, params.blockSize * params.hiddenDim * sizeof(float), &b[1] },
            { params.dynamicCoeffs, params.blockSize * 2 * params.kernelSize * nGroups * sizeof(float), &b[2] },
            { params.baseWeights, 2 * params.kernelSize * params.hiddenDim * sizeof(float), &b[3] } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kDflash2DynamicConv, 0, b[0], b[1], b[2], b[3],
            static_cast<ClUInt>(params.hiddenDim), static_cast<ClUInt>(params.blockSize),
            static_cast<ClUInt>(params.kernelSize), static_cast<ClUInt>(params.groupSize),
            static_cast<ClUInt>(params.side)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch2DAuto(m_lib.api(), m_queue, m_kDflash2DynamicConv, params.hiddenDim, params.blockSize);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::splitInterleaved(compute::BufferId firstOut,
    compute::BufferId secondOut, compute::BufferId src, std::size_t numGroups, std::size_t halfWidth) noexcept
{
    if ((numGroups == 0) || (halfWidth == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> halfElems = checkedMul(numGroups, halfWidth);
    const std::optional<std::size_t> halfBytes = halfElems ? floatBytes(*halfElems) : std::nullopt;
    const std::optional<std::size_t> srcBytes  = halfElems ? floatBytes2D(*halfElems, 2) : std::nullopt;
    if (!halfBytes || !srcBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem fBuf  = nullptr;
    ClMem sBuf  = nullptr;
    ClMem inBuf = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers(
            { { firstOut, *halfBytes, &fBuf }, { secondOut, *halfBytes, &sBuf }, { src, *srcBytes, &inBuf } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kSplitInterleaved, 0, fBuf, sBuf, inBuf, static_cast<ClUInt>(numGroups),
            static_cast<ClUInt>(halfWidth)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1D(m_kSplitInterleaved, *halfElems);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::headRmsNorm(const compute::HeadRmsNormParams& params) noexcept
{
    if ((params.numHeads == 0) || (params.headDim == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    if (!validEps(params.eps))
        return std::unexpected(compute::ErrorCode::InvalidParameter);
    const std::optional<std::size_t> totalBytes = floatBytes2D(params.numHeads, params.headDim);
    const std::optional<std::size_t> wBytes     = floatBytes(params.headDim);
    if (!totalBytes || !wBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem dBuf = nullptr;
    ClMem sBuf = nullptr;
    ClMem wBuf = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.dst, *totalBytes, &dBuf },
            { params.src, *totalBytes, &sBuf }, { params.weight, *wBytes, &wBuf } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kHeadRmsNorm, 0, dBuf, sBuf, wBuf, static_cast<ClUInt>(params.numHeads),
            static_cast<ClUInt>(params.headDim), params.eps))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1DWithLocal(m_kHeadRmsNorm, params.numHeads * 64, 64);
}

namespace {

/// @brief Validates and computes minimum gate element count for `headRmsNormSigmoidMul`.
/// @param[in] params Operation parameters.
/// @param[in] elems Total output elements (`numHeads * headDim`).
/// @return Required gate element count, or shape/size error.
/// @throws None (noexcept).
/// @satisfies OCL-003-19
[[nodiscard]] std::expected<std::size_t, compute::ErrorCode> computeHeadRmsNormGateElems(
    const compute::HeadRmsNormSigmoidMulParams& params, std::size_t elems) noexcept
{
    if (params.gateRowStride == 0) {
        if (params.gateOffset > std::numeric_limits<std::size_t>::max() - elems)
            return std::unexpected(compute::ErrorCode::InvalidSize);
        return params.gateOffset + elems;
    }
    if ((params.headsPerToken == 0) || ((params.numHeads % params.headsPerToken) != 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> tokenSlice = checkedMul(params.headsPerToken, params.headDim);
    if (!tokenSlice || (params.gateOffset > params.gateRowStride)
        || (*tokenSlice > params.gateRowStride - params.gateOffset))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::size_t batch              = params.numHeads / params.headsPerToken;
    const std::optional<std::size_t> str = checkedMul(batch - 1, params.gateRowStride);
    if (!str || (*str > std::numeric_limits<std::size_t>::max() - (params.gateOffset + *tokenSlice)))
        return std::unexpected(compute::ErrorCode::InvalidSize);
    return *str + params.gateOffset + *tokenSlice;
}

} // namespace

std::expected<void, compute::ErrorCode> OpenCLBackend::headRmsNormSigmoidMul(
    const compute::HeadRmsNormSigmoidMulParams& params) noexcept
{
    if ((params.numHeads == 0) || (params.headDim == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> elems = checkedMul(params.numHeads, params.headDim);
    if (!elems)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    const std::expected<std::size_t, compute::ErrorCode> gateElems = computeHeadRmsNormGateElems(params, *elems);
    if (!gateElems)
        return std::unexpected(gateElems.error());
    const std::optional<std::size_t> sBytes = floatBytes(*elems);
    const std::optional<std::size_t> gBytes = floatBytes(*gateElems);
    const std::optional<std::size_t> wBytes = floatBytes(params.headDim);
    if (!sBytes || !gBytes || !wBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem b[4] {};
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.dst, *sBytes, &b[0] },
            { params.src, *sBytes, &b[1] }, { params.gate, *gBytes, &b[2] }, { params.weight, *wBytes, &b[3] } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kHeadRmsNormSigmoidMul, 0, b[0], b[1], b[2], b[3],
            static_cast<ClUInt>(params.numHeads), static_cast<ClUInt>(params.headDim), params.eps,
            static_cast<ClUInt>(params.gateOffset), static_cast<ClUInt>(params.gateRowStride),
            static_cast<ClUInt>(params.headsPerToken)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    const std::size_t local = static_cast<unsigned long>(m_headRmsNormSigMulWave32 ? 32 : 64);
    return launch1DWithLocal(m_kHeadRmsNormSigmoidMul, params.numHeads * local, local);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::sigmoidMul(
    compute::BufferId dst, compute::BufferId a, compute::BufferId gate, std::size_t count) noexcept
{
    if (count == 0)
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> bytes = floatBytes(count);
    if (!bytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem dBuf = nullptr;
    ClMem aBuf = nullptr;
    ClMem gBuf = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { dst, *bytes, &dBuf }, { a, *bytes, &aBuf }, { gate, *bytes, &gBuf } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kSigmoidMul, 0, dBuf, aBuf, gBuf, static_cast<ClUInt>(count)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1D(m_kSigmoidMul, count);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::addRmsNorm(const compute::AddRmsNormParams& params) noexcept
{
    if (params.count == 0)
        return std::unexpected(compute::ErrorCode::InvalidShape);
    if (!validEps(params.eps))
        return std::unexpected(compute::ErrorCode::InvalidParameter);
    const std::optional<std::size_t> bytes = floatBytes(params.count);
    if (!bytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem b[4] {};
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.normOut, *bytes, &b[0] },
            { params.xInOut, *bytes, &b[1] }, { params.residual, *bytes, &b[2] }, { params.weight, *bytes, &b[3] } });
        !ok)
        return ok;
    if (!detail::setArgs(
            m_lib.api(), m_kAddRmsNorm, 0, b[0], b[1], b[2], b[3], static_cast<ClUInt>(params.count), params.eps))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1DWithLocal(m_kAddRmsNorm, 256, 256);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::embeddingLookupF32(compute::BufferId dst,
    compute::BufferId weights, std::size_t tokenId, std::size_t vocabSize, std::size_t cols) noexcept
{
    if ((vocabSize == 0) || (cols == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    if (tokenId >= vocabSize)
        return std::unexpected(compute::ErrorCode::OutOfBounds);
    const std::optional<std::size_t> dBytes = floatBytes(cols);
    const std::optional<std::size_t> wBytes = floatBytes2D(vocabSize, cols);
    if (!dBytes || !wBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem dBuf = nullptr;
    ClMem wBuf = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { dst, *dBytes, &dBuf }, { weights, *wBytes, &wBuf } });
        !ok)
        return ok;
    if (!detail::setArgs(
            m_lib.api(), m_kEmbF32, 0, dBuf, wBuf, static_cast<ClUInt>(tokenId), static_cast<ClUInt>(cols)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1D(m_kEmbF32, cols);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::embeddingLookupQ4K(compute::BufferId dst,
    compute::BufferId q4kWeights, std::size_t tokenId, std::size_t vocabSize, std::size_t cols) noexcept
{
    if ((vocabSize == 0) || (cols == 0) || ((cols % 256) != 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    if (tokenId >= vocabSize)
        return std::unexpected(compute::ErrorCode::OutOfBounds);
    const std::optional<std::size_t> wBytes = quantTableBytes(vocabSize, cols, 144);
    const std::optional<std::size_t> dBytes = floatBytes(cols);
    if (!wBytes || !dBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem dBuf = nullptr;
    ClMem wBuf = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { dst, *dBytes, &dBuf }, { q4kWeights, *wBytes, &wBuf } });
        !ok)
        return ok;
    return dispatchQuantEmbedding(m_lib.api(), m_queue, m_kEmbQ4K, { dBuf, wBuf, tokenId, cols });
}

std::expected<void, compute::ErrorCode> OpenCLBackend::embeddingLookupQ5K(compute::BufferId dst,
    compute::BufferId q5kWeights, std::size_t tokenId, std::size_t vocabSize, std::size_t cols) noexcept
{
    if ((vocabSize == 0) || (cols == 0) || ((cols % 256) != 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    if (tokenId >= vocabSize)
        return std::unexpected(compute::ErrorCode::OutOfBounds);
    const std::optional<std::size_t> wBytes = quantTableBytes(vocabSize, cols, 176);
    const std::optional<std::size_t> dBytes = floatBytes(cols);
    if (!wBytes || !dBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem dBuf = nullptr;
    ClMem wBuf = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { dst, *dBytes, &dBuf }, { q5kWeights, *wBytes, &wBuf } });
        !ok)
        return ok;
    return dispatchQuantEmbedding(m_lib.api(), m_queue, m_kEmbQ5K, { dBuf, wBuf, tokenId, cols });
}

std::expected<void, compute::ErrorCode> OpenCLBackend::embeddingLookupQ6K(compute::BufferId dst,
    compute::BufferId q6kWeights, std::size_t tokenId, std::size_t vocabSize, std::size_t cols) noexcept
{
    if ((vocabSize == 0) || (cols == 0) || ((cols % 256) != 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    if (tokenId >= vocabSize)
        return std::unexpected(compute::ErrorCode::OutOfBounds);
    const std::optional<std::size_t> wBytes = quantTableBytes(vocabSize, cols, 210);
    const std::optional<std::size_t> dBytes = floatBytes(cols);
    if (!wBytes || !dBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem dBuf = nullptr;
    ClMem wBuf = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { dst, *dBytes, &dBuf }, { q6kWeights, *wBytes, &wBuf } });
        !ok)
        return ok;
    return dispatchQuantEmbedding(m_lib.api(), m_queue, m_kEmbQ6K, { dBuf, wBuf, tokenId, cols });
}

} // namespace opencl
