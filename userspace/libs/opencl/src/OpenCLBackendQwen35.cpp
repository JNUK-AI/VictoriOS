// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / OCL-001, OCL-002, OCL-003.
#include "OpenCLBackendInternal.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>

namespace opencl {

using detail::checkedMul;
using detail::floatBytes;

namespace {

/// @brief Computes overflow-checked float byte count for a 2D product `a * b`.
/// @param[in] a First dimension.
/// @param[in] b Second dimension.
/// @return Byte count, or `std::nullopt` on overflow.
/// @throws None (noexcept).
/// @satisfies OCL-003-09
[[nodiscard]] std::optional<std::size_t> floatBytes2D(std::size_t a, std::size_t b) noexcept
{
    const std::optional<std::size_t> elems = checkedMul(a, b);
    if (!elems)
        return std::nullopt;
    return floatBytes(*elems);
}

/// @brief Computes overflow-checked float byte count for a 3D product `a * b * c`.
/// @param[in] a First dimension.
/// @param[in] b Second dimension.
/// @param[in] c Third dimension.
/// @return Byte count, or `std::nullopt` on overflow.
/// @throws None (noexcept).
/// @satisfies OCL-003-09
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

/// @brief Computes `2 * numKHeads * stateDim + numVHeads * stateDim` with overflow checks.
/// @param[in] numKHeads Key head count.
/// @param[in] numVHeads Value head count.
/// @param[in] stateDim Per-head state dimension.
/// @return Total query-key-value element count per token, or `std::nullopt` on overflow.
/// @throws None (noexcept).
/// @satisfies OCL-003-09
[[nodiscard]] std::optional<std::size_t> deltaNetQkvElems(
    std::size_t numKHeads, std::size_t numVHeads, std::size_t stateDim) noexcept
{
    const std::optional<std::size_t> kElems = checkedMul(numKHeads, stateDim);
    const std::optional<std::size_t> vElems = checkedMul(numVHeads, stateDim);
    if (!kElems || !vElems || (*kElems > std::numeric_limits<std::size_t>::max() / 2))
        return std::nullopt;
    const std::size_t twoK = 2 * *kElems;
    if (twoK > std::numeric_limits<std::size_t>::max() - *vElems)
        return std::nullopt;
    return twoK + *vElems;
}

/// @brief Validates `batch - 1` snapshot buffers and pads unused slots up to 7 with `sn[0]`.
/// @param[in] snapBuffers Caller snapshot buffer IDs.
/// @param[in] batch Active speculative batch size (`2..8`).
/// @param[out] outIds Padded 7-element array of buffer IDs.
/// @throws None (noexcept).
/// @satisfies OCL-003-09
void fillSnapIds(std::span<const compute::BufferId> snapBuffers, std::size_t batch,
    std::array<compute::BufferId, 7>& outIds) noexcept
{
    for (std::size_t i = 0; i < 7; ++i)
        outIds[i] = (i + 1 < batch) ? snapBuffers[i] : snapBuffers[0];
}

/// @brief Validates DeltaNet head counts, state dimension, and epsilon.
/// @param[in] numKHeads Key head count.
/// @param[in] numVHeads Value head count.
/// @param[in] stateDim Per-head state dimension.
/// @return `true` when head counts and state dimension are valid.
/// @throws None (noexcept).
/// @satisfies OCL-003-09
[[nodiscard]] bool validDeltaNetHeads(std::size_t numKHeads, std::size_t numVHeads, std::size_t stateDim) noexcept
{
    return (numKHeads != 0) && (numVHeads != 0) && (stateDim != 0) && ((numVHeads % numKHeads) == 0);
}

/// @brief Selects the kernel, global size, and local size for `gatedDeltaNetBatch`.
/// @satisfies OCL-003-09
struct DeltaNetBatchLaunch {
    ClKernel kernel { nullptr }; ///< Selected OpenCL kernel.
    std::size_t global { 0 }; ///< Global 1D work-item count.
    std::size_t local { 128 }; ///< Local 1D workgroup size.
};

/// @brief Chooses the optimal DeltaNet batch kernel and launch geometry.
/// @param[in] wyChunk16 Chunkwise WY kernel for `gfx1200` (nullable).
/// @param[in] rdna4 Register-resident batch kernel for `gfx1200` (nullable).
/// @param[in] generic Portable OpenCL 1.2 batch kernel.
/// @param[in] params Batch dimensions.
/// @return Selected `DeltaNetBatchLaunch`.
/// @throws None (noexcept).
/// @satisfies OCL-003-09
[[nodiscard]] DeltaNetBatchLaunch selectDeltaNetBatchLaunch(
    ClKernel wyChunk16, ClKernel rdna4, ClKernel generic, const compute::GatedDeltaNetBatchParams& params) noexcept
{
    if ((wyChunk16 != nullptr) && (params.headDim == 128) && (params.batch >= 16))
        return { wyChunk16, params.numHeads * 256, 128 };
    if ((rdna4 != nullptr) && (params.headDim == 128))
        return { rdna4, params.numHeads * 256, 256 };
    return { generic, params.numHeads * 128, 128 };
}

} // namespace

std::expected<void, compute::ErrorCode> OpenCLBackend::gatedDeltaNetStep(
    const compute::GatedDeltaNetStepParams& params) noexcept
{
    if ((params.numHeads == 0) || (params.headDim == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> vecBytes   = floatBytes2D(params.numHeads, params.headDim);
    const std::optional<std::size_t> stateBytes = floatBytes3D(params.numHeads, params.headDim, params.headDim);
    const std::optional<std::size_t> headBytes  = floatBytes(params.numHeads);
    if (!vecBytes || !stateBytes || !headBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem outBuf = nullptr;
    ClMem sBuf   = nullptr;
    ClMem qBuf   = nullptr;
    ClMem kBuf   = nullptr;
    ClMem vBuf   = nullptr;
    ClMem dBuf   = nullptr;
    ClMem bBuf   = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.out, *vecBytes, &outBuf },
            { params.stateBuf, *stateBytes, &sBuf }, { params.q, *vecBytes, &qBuf }, { params.k, *vecBytes, &kBuf },
            { params.v, *vecBytes, &vBuf }, { params.decay, *headBytes, &dBuf }, { params.beta, *headBytes, &bBuf } });
        !ok)
        return ok;
    const bool useRdna4 = (m_kGatedDeltaNetRDNA4 != nullptr) && (params.headDim == 128);
    const ClKernel k    = useRdna4 ? m_kGatedDeltaNetRDNA4 : m_kGatedDeltaNet;
    if (!detail::setArgs(m_lib.api(), k, 0, outBuf, sBuf, qBuf, kBuf, vBuf, dBuf, bBuf,
            static_cast<ClUInt>(params.numHeads), static_cast<ClUInt>(params.headDim)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    const std::size_t local = static_cast<unsigned long>(useRdna4 ? 256 : 128);
    return launch1DWithLocal(k, params.numHeads * local, local);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::causalConv1dSilu(
    const compute::CausalConv1dSiluParams& params) noexcept
{
    if ((params.convDim == 0) || (params.kernelSize < 2))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> vecBytes   = floatBytes(params.convDim);
    const std::optional<std::size_t> stateBytes = floatBytes2D(params.convDim, params.kernelSize - 1);
    const std::optional<std::size_t> wBytes     = floatBytes2D(params.convDim, params.kernelSize);
    if (!vecBytes || !stateBytes || !wBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem oBuf = nullptr;
    ClMem sBuf = nullptr;
    ClMem iBuf = nullptr;
    ClMem wBuf = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.out, *vecBytes, &oBuf }, { params.convState, *stateBytes, &sBuf },
            { params.input, *vecBytes, &iBuf }, { params.weights, *wBytes, &wBuf } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kCausalConv1dSilu, 0, oBuf, sBuf, iBuf, wBuf,
            static_cast<ClUInt>(params.convDim), static_cast<ClUInt>(params.kernelSize)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1D(m_kCausalConv1dSilu, params.convDim);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::deltaNetPrepare(
    const compute::DeltaNetPrepareParams& params) noexcept
{
    if (!validDeltaNetHeads(params.numKHeads, params.numVHeads, params.stateDim))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    if (!std::isfinite(params.eps) || (params.eps <= 0.0F))
        return std::unexpected(compute::ErrorCode::InvalidParameter);
    const std::optional<std::size_t> qkvElems = deltaNetQkvElems(params.numKHeads, params.numVHeads, params.stateDim);
    if (!detail::validDeltaPrepareExtent(qkvElems, params.alphaOffset, params.numVHeads))
        return std::unexpected(compute::ErrorCode::InvalidSize);
    const std::optional<std::size_t> vBytes   = floatBytes2D(params.numVHeads, params.stateDim);
    const std::optional<std::size_t> qkvBytes = floatBytes(*qkvElems);
    const std::optional<std::size_t> hBytes   = floatBytes(params.numVHeads);
    const std::optional<std::size_t> aBytes   = floatBytes(params.alphaOffset + params.numVHeads);
    if (!vBytes || !qkvBytes || !hBytes || !aBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem b[10] {};
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.qOut, *vBytes, &b[0] }, { params.kOut, *vBytes, &b[1] },
            { params.vOut, *vBytes, &b[2] }, { params.decayOut, *hBytes, &b[3] }, { params.betaOut, *hBytes, &b[4] },
            { params.convQkv, *qkvBytes, &b[5] }, { params.alphaRaw, *aBytes, &b[6] },
            { params.betaRaw, *hBytes, &b[7] }, { params.dtBias, *hBytes, &b[8] }, { params.ssmA, *hBytes, &b[9] } });
        !ok)
        return ok;
    // OCL-003-27. The generic reduction needs both waves, even for a 128-wide head.
    const std::size_t local = detail::deltaPrepareLocalSize(params.stateDim, m_kDeltaPrepareWave != nullptr);
    const ClKernel kernel   = local == 32U ? m_kDeltaPrepareWave : m_kDeltaNetPrepare;
    if (!detail::setArgs(m_lib.api(), kernel, 0, b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7], b[8], b[9],
            static_cast<ClUInt>(params.numKHeads), static_cast<ClUInt>(params.numVHeads),
            static_cast<ClUInt>(params.stateDim), params.eps, static_cast<ClUInt>(params.alphaOffset)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1DWithLocal(kernel, params.numVHeads * local, local);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::gatedRmsNormSilu(
    const compute::GatedRmsNormSiluParams& params) noexcept
{
    if ((params.numHeads == 0) || (params.headDim == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    if (!std::isfinite(params.eps) || (params.eps <= 0.0F))
        return std::unexpected(compute::ErrorCode::InvalidParameter);
    const std::optional<std::size_t> totalBytes = floatBytes2D(params.numHeads, params.headDim);
    const std::optional<std::size_t> wBytes     = floatBytes(params.headDim);
    if (!totalBytes || !wBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem dBuf = nullptr;
    ClMem sBuf = nullptr;
    ClMem wBuf = nullptr;
    ClMem gBuf = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.dst, *totalBytes, &dBuf }, { params.src, *totalBytes, &sBuf },
            { params.weight, *wBytes, &wBuf }, { params.gate, *totalBytes, &gBuf } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kGatedRmsNormSilu, 0, dBuf, sBuf, wBuf, gBuf,
            static_cast<ClUInt>(params.numHeads), static_cast<ClUInt>(params.headDim), params.eps))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1DWithLocal(m_kGatedRmsNormSilu, params.numHeads * 64, 64);
}

namespace {

/// @brief Validates strided `causalConv1dSiluBatch` input geometry and returns byte size.
/// @param[in] params Batched causal convolution parameters.
/// @return Input tensor byte count on success, or `compute::ErrorCode`.
/// @throws None (noexcept).
/// @satisfies OCL-003-09
[[nodiscard]] std::expected<std::size_t, compute::ErrorCode> conv1dBatchInputBytes(
    const compute::CausalConv1dSiluBatchParams& params) noexcept
{
    if ((params.convDim == 0) || (params.kernelSize < 2) || (params.batch == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::size_t effStride = (params.inputStride > 0) ? params.inputStride : params.convDim;
    if ((params.inputOffset > effStride) || (params.convDim > effStride - params.inputOffset))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> inBytes = floatBytes2D(params.batch, effStride);
    if (!inBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    return *inBytes;
}

/// @brief Validates one strided `(offset, len)` span against `stride`.
/// @param[in] offset Starting element offset inside one row.
/// @param[in] len Active element count to read.
/// @param[in] stride Row stride in elements.
/// @return `true` when `[offset, offset + len)` stays within `stride`.
/// @throws None (noexcept).
/// @satisfies OCL-003-20
[[nodiscard]] bool validStridedSlice(std::size_t offset, std::size_t len, std::size_t stride) noexcept
{
    return (offset <= stride) && (len <= (stride - offset));
}

/// @brief Validates non-zero offset layout for `deltaNetPrepareBatch`.
/// @param[in] params DeltaNet batch preparation parameters.
/// @return Pair `{alphaBytes, betaBytes}` on success, or `compute::ErrorCode`.
/// @throws None (noexcept).
/// @satisfies OCL-003-20
[[nodiscard]] std::expected<std::pair<std::size_t, std::size_t>, compute::ErrorCode> deltaNetOffsetBytes(
    const compute::DeltaNetPrepareBatchParams& params) noexcept
{
    const std::optional<std::size_t> bhElems = checkedMul(params.batch, params.numVHeads);
    if (!bhElems || (params.alphaOffset > std::numeric_limits<std::size_t>::max() - *bhElems)
        || (params.betaOffset > std::numeric_limits<std::size_t>::max() - *bhElems))
        return std::unexpected(compute::ErrorCode::InvalidSize);
    const std::optional<std::size_t> aBytes = floatBytes(params.alphaOffset + *bhElems);
    const std::optional<std::size_t> bBytes = floatBytes(params.betaOffset + *bhElems);
    if (!aBytes || !bBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    return std::pair<std::size_t, std::size_t> { *aBytes, *bBytes };
}

/// @brief Validates strided `deltaNetPrepareBatch` alpha/beta geometry and returns `(aBytes, bBytes)`.
/// @param[in] params DeltaNet batch preparation parameters.
/// @param[in] bhBytes Contiguous `batch * numVHeads` byte count.
/// @return Pair `{alphaBytes, betaBytes}` on success, or `compute::ErrorCode`.
/// @throws None (noexcept).
/// @satisfies OCL-003-20
[[nodiscard]] std::expected<std::pair<std::size_t, std::size_t>, compute::ErrorCode> deltaNetAlphaBetaBytes(
    const compute::DeltaNetPrepareBatchParams& params, std::size_t bhBytes) noexcept
{
    if (params.betaAlphaStride > 0) {
        if (!validStridedSlice(params.alphaOffset, params.numVHeads, params.betaAlphaStride)
            || !validStridedSlice(params.betaOffset, params.numVHeads, params.betaAlphaStride))
            return std::unexpected(compute::ErrorCode::InvalidShape);
        const std::optional<std::size_t> bytes = floatBytes2D(params.batch, params.betaAlphaStride);
        if (!bytes)
            return std::unexpected(compute::ErrorCode::InvalidSize);
        return std::pair<std::size_t, std::size_t> { *bytes, *bytes };
    }
    if ((params.alphaOffset > 0) || (params.betaOffset > 0)) {
        return deltaNetOffsetBytes(params);
    }
    return std::pair<std::size_t, std::size_t> { bhBytes, bhBytes };
}

/// @brief Computes validated byte sizes for `deltaNetPrepareBatch` tensors.
/// @param[in] params DeltaNet batch preparation parameters.
/// @return Array of six validated buffer byte sizes, or `compute::ErrorCode`.
/// @throws None (noexcept).
/// @satisfies OCL-003-20
[[nodiscard]] std::expected<std::array<std::size_t, 6>, compute::ErrorCode> deltaNetBatchBufferBytes(
    const compute::DeltaNetPrepareBatchParams& params) noexcept
{
    if ((params.batch == 0) || !validDeltaNetHeads(params.numKHeads, params.numVHeads, params.stateDim))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    if (!std::isfinite(params.eps) || (params.eps <= 0.0F))
        return std::unexpected(compute::ErrorCode::InvalidParameter);
    const std::optional<std::size_t> qkvElems  = deltaNetQkvElems(params.numKHeads, params.numVHeads, params.stateDim);
    const std::optional<std::size_t> bvBytes   = floatBytes3D(params.batch, params.numVHeads, params.stateDim);
    const std::optional<std::size_t> bqkvBytes = qkvElems ? floatBytes2D(params.batch, *qkvElems) : std::nullopt;
    const std::optional<std::size_t> bhBytes   = floatBytes2D(params.batch, params.numVHeads);
    const std::optional<std::size_t> hBytes    = floatBytes(params.numVHeads);
    if (!bvBytes || !bqkvBytes || !bhBytes || !hBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    const std::expected<std::pair<std::size_t, std::size_t>, compute::ErrorCode> abBytes
        = deltaNetAlphaBetaBytes(params, *bhBytes);
    if (!abBytes)
        return std::unexpected(abBytes.error());
    return std::array<std::size_t, 6> { *bvBytes, *bqkvBytes, *bhBytes, *hBytes, abBytes->first, abBytes->second };
}

} // namespace

std::expected<void, compute::ErrorCode> OpenCLBackend::causalConv1dSiluBatch(
    const compute::CausalConv1dSiluBatchParams& params) noexcept
{
    const std::expected<std::size_t, compute::ErrorCode> inBytes = conv1dBatchInputBytes(params);
    if (!inBytes)
        return std::unexpected(inBytes.error());
    const std::optional<std::size_t> vecBytes   = floatBytes2D(params.batch, params.convDim);
    const std::optional<std::size_t> stateBytes = floatBytes2D(params.convDim, params.kernelSize - 1);
    const std::optional<std::size_t> wBytes     = floatBytes2D(params.convDim, params.kernelSize);
    if (!vecBytes || !stateBytes || !wBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem oBuf = nullptr;
    ClMem sBuf = nullptr;
    ClMem iBuf = nullptr;
    ClMem wBuf = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.out, *vecBytes, &oBuf }, { params.convState, *stateBytes, &sBuf },
            { params.input, *inBytes, &iBuf }, { params.weights, *wBytes, &wBuf } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kCausalConv1dSiluBatch, 0, oBuf, sBuf, iBuf, wBuf,
            static_cast<ClUInt>(params.convDim), static_cast<ClUInt>(params.kernelSize),
            static_cast<ClUInt>(params.batch), static_cast<ClUInt>(params.inputStride),
            static_cast<ClUInt>(params.inputOffset)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1D(m_kCausalConv1dSiluBatch, params.convDim);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::deltaNetPrepareBatch(
    const compute::DeltaNetPrepareBatchParams& params) noexcept
{
    const std::expected<std::array<std::size_t, 6>, compute::ErrorCode> sz = deltaNetBatchBufferBytes(params);
    if (!sz)
        return std::unexpected(sz.error());
    ClMem b[10] {};
    const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.qOut, (*sz)[0], &b[0] },
        { params.kOut, (*sz)[0], &b[1] }, { params.vOut, (*sz)[0], &b[2] }, { params.decayOut, (*sz)[2], &b[3] },
        { params.betaOut, (*sz)[2], &b[4] }, { params.convQkv, (*sz)[1], &b[5] }, { params.alphaRaw, (*sz)[4], &b[6] },
        { params.betaRaw, (*sz)[5], &b[7] }, { params.dtBias, (*sz)[3], &b[8] }, { params.ssmA, (*sz)[3], &b[9] } });
    if (!ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kDeltaNetPrepareBatch, 0, b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7], b[8],
            b[9], static_cast<ClUInt>(params.numKHeads), static_cast<ClUInt>(params.numVHeads),
            static_cast<ClUInt>(params.stateDim), params.eps, static_cast<ClUInt>(params.betaAlphaStride),
            static_cast<ClUInt>(params.alphaOffset), static_cast<ClUInt>(params.betaOffset)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch2DWithLocal(m_kDeltaNetPrepareBatch, params.numVHeads * 64, params.batch, 64, 1);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::gatedDeltaNetBatch(
    const compute::GatedDeltaNetBatchParams& params) noexcept
{
    if ((params.batch == 0) || (params.numHeads == 0) || (params.headDim == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> bVecBytes  = floatBytes3D(params.batch, params.numHeads, params.headDim);
    const std::optional<std::size_t> stateBytes = floatBytes3D(params.numHeads, params.headDim, params.headDim);
    const std::optional<std::size_t> bhBytes    = floatBytes2D(params.batch, params.numHeads);
    if (!bVecBytes || !stateBytes || !bhBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem b[7] {};
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.out, *bVecBytes, &b[0] },
            { params.stateBuf, *stateBytes, &b[1] }, { params.q, *bVecBytes, &b[2] }, { params.k, *bVecBytes, &b[3] },
            { params.v, *bVecBytes, &b[4] }, { params.decay, *bhBytes, &b[5] }, { params.beta, *bhBytes, &b[6] } });
        !ok)
        return ok;
    const DeltaNetBatchLaunch launch = selectDeltaNetBatchLaunch(
        m_kGatedDeltaNetWyChunk16RDNA4, m_kGatedDeltaNetBatchRDNA4, m_kGatedDeltaNetBatch, params);
    if (!detail::setArgs(m_lib.api(), launch.kernel, 0, b[0], b[1], b[2], b[3], b[4], b[5], b[6],
            static_cast<ClUInt>(params.numHeads), static_cast<ClUInt>(params.headDim),
            static_cast<ClUInt>(params.batch)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1DWithLocal(launch.kernel, launch.global, launch.local);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::causalConv1dSiluBatchSnap(
    const compute::CausalConv1dSiluBatchSnapParams& params) noexcept
{
    if ((params.convDim == 0) || (params.kernelSize < 2) || (params.batch < 2) || (params.batch > 8)
        || (params.snapBuffers.size() < params.batch - 1))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::size_t effStride = (params.inputStride > 0) ? params.inputStride : params.convDim;
    if ((params.inputOffset > effStride) || (params.convDim > effStride - params.inputOffset))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::size_t stateBytes = params.convDim * (params.kernelSize - 1) * sizeof(float);
    const std::size_t vecBytes   = params.batch * params.convDim * sizeof(float);
    const std::size_t inBytes    = params.batch * effStride * sizeof(float);
    const std::size_t wBytes     = params.convDim * params.kernelSize * sizeof(float);
    std::array<compute::BufferId, 7> snapIds {};
    fillSnapIds(params.snapBuffers, params.batch, snapIds);
    ClMem b[11] {};
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.out, vecBytes, &b[0] }, { params.convState, stateBytes, &b[1] },
            { params.input, inBytes, &b[2] }, { params.weights, wBytes, &b[3] }, { snapIds[0], stateBytes, &b[4] },
            { snapIds[1], stateBytes, &b[5] }, { snapIds[2], stateBytes, &b[6] }, { snapIds[3], stateBytes, &b[7] },
            { snapIds[4], stateBytes, &b[8] }, { snapIds[5], stateBytes, &b[9] }, { snapIds[6], stateBytes, &b[10] } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kCausalConv1dSiluBatchSnap, 0, b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7],
            b[8], b[9], b[10], static_cast<ClUInt>(params.convDim), static_cast<ClUInt>(params.kernelSize),
            static_cast<ClUInt>(params.batch), static_cast<ClUInt>(params.inputStride),
            static_cast<ClUInt>(params.inputOffset)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1D(m_kCausalConv1dSiluBatchSnap, params.convDim);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::gatedDeltaNetBatchSnap(
    const compute::GatedDeltaNetBatchSnapParams& params) noexcept
{
    if ((params.numHeads == 0) || (params.headDim == 0) || (params.batch < 2) || (params.batch > 8)
        || (params.snapBuffers.size() < params.batch - 1))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::size_t vecBytes    = params.batch * params.numHeads * params.headDim * sizeof(float);
    const std::size_t scalarBytes = params.batch * params.numHeads * sizeof(float);
    const std::size_t stateBytes  = params.numHeads * params.headDim * params.headDim * sizeof(float);
    std::array<compute::BufferId, 7> snapIds {};
    fillSnapIds(params.snapBuffers, params.batch, snapIds);
    ClMem b[14] {};
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.out, vecBytes, &b[0] },
            { params.stateBuf, stateBytes, &b[1] }, { params.q, vecBytes, &b[2] }, { params.k, vecBytes, &b[3] },
            { params.v, vecBytes, &b[4] }, { params.decay, scalarBytes, &b[5] }, { params.beta, scalarBytes, &b[6] },
            { snapIds[0], stateBytes, &b[7] }, { snapIds[1], stateBytes, &b[8] }, { snapIds[2], stateBytes, &b[9] },
            { snapIds[3], stateBytes, &b[10] }, { snapIds[4], stateBytes, &b[11] }, { snapIds[5], stateBytes, &b[12] },
            { snapIds[6], stateBytes, &b[13] } });
        !ok)
        return ok;
    const bool useRdna4  = ((m_kGatedDeltaNetBatchSnapRDNA4 != nullptr) && (params.headDim == 128));
    const ClKernel kSnap = useRdna4 ? m_kGatedDeltaNetBatchSnapRDNA4 : m_kGatedDeltaNetBatchSnap;
    if (!detail::setArgs(m_lib.api(), kSnap, 0, b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7], b[8], b[9], b[10],
            b[11], b[12], b[13], static_cast<ClUInt>(params.numHeads), static_cast<ClUInt>(params.headDim),
            static_cast<ClUInt>(params.batch)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    const std::size_t localSz = static_cast<unsigned long>(useRdna4 ? 256 : 128);
    return launch1DWithLocal(kSnap, params.numHeads * localSz, localSz);
}

} // namespace opencl
