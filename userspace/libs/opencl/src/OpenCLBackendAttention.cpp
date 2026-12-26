// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / OCL-001, OCL-002, OCL-003.
#include "OpenCLBackendInternal.hpp"

#include <algorithm>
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

/// @brief Validates head and rotary shape parameters for RoPE kernels.
/// @param[in] numHeads Head count.
/// @param[in] headDim Per-head dimension.
/// @param[in] effectiveRotary Active rotary dimension.
/// @return `true` when shape dimensions are valid.
/// @throws None (noexcept).
/// @satisfies OCL-003-05
[[nodiscard]] bool validRopeShape(std::size_t numHeads, std::size_t headDim, std::size_t effectiveRotary) noexcept
{
    return (numHeads != 0) && (headDim != 0) && ((headDim % 2) == 0) && (effectiveRotary != 0)
        && (effectiveRotary <= headDim) && ((effectiveRotary % 2) == 0);
}

/// @brief Checks whether `headDim` meets alignment requirements for `kvType`.
/// @param[in] kvType KV cache quantisation type.
/// @param[in] headDim Per-head dimension.
/// @return `true` when `headDim` is valid for `kvType`.
/// @throws None (noexcept).
/// @satisfies OCL-003-05
[[nodiscard]] bool validKvHeadAlignment(compute::KvCacheType kvType, std::size_t headDim) noexcept
{
    const bool isBlockQuant = (kvType == compute::KvCacheType::Q8_0) || (kvType == compute::KvCacheType::Q4_0);
    return !isBlockQuant || ((headDim % 32) == 0);
}

/// @brief Validates common GQA head counts, head dimension, and scale factor.
/// @param[in] numQHeads Query head count.
/// @param[in] numKVHeads Key/value head count.
/// @param[in] headDim Per-head dimension.
/// @param[in] scale Attention logit scale.
/// @return `true` when GQA dimensions and scale are valid.
/// @throws None (noexcept).
/// @satisfies OCL-003-05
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
/// @satisfies OCL-003-05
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
/// @satisfies OCL-003-05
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

/// @brief Bundles fused head RMSNorm and RoPE validation inputs.
/// @satisfies OCL-003-05
struct NormRopeValidation {
    std::size_t numHeads { 0 }; ///< Head count.
    std::size_t headDim { 0 }; ///< Per-head dimension.
    std::size_t batch { 0 }; ///< Batch size.
    std::size_t ropeDim { 0 }; ///< Rotary dimension.
    float freqBase { 0.0F }; ///< RoPE frequency base.
    float eps { 0.0F }; ///< RMSNorm epsilon.
};

/// @brief Validates fused head RMSNorm and RoPE parameters.
/// @param[in] v Parameter bundle to check.
/// @return `true` when all dimensions and scalars are valid.
/// @throws None (noexcept).
/// @satisfies OCL-003-05
[[nodiscard]] bool validNormRopeParams(const NormRopeValidation& v) noexcept
{
    return (v.numHeads != 0) && (v.headDim != 0) && (v.batch != 0) && ((v.headDim % 2) == 0) && (v.ropeDim <= v.headDim)
        && ((v.ropeDim % 2) == 0) && (v.freqBase > 0.0F) && (v.eps > 0.0F);
}

/// @brief Computes work-item count for quantised KV cache append kernels.
/// @param[in] kvType KV cache quantisation type.
/// @param[in] totalElems Total float elements (`batch * kvDim`).
/// @param[in] batch Batch size.
/// @param[in] kvDim Per-token KV dimension.
/// @return Global work-item count.
/// @throws None (noexcept).
/// @satisfies OCL-003-05
[[nodiscard]] std::size_t kvQuantWorkItems(
    compute::KvCacheType kvType, std::size_t totalElems, std::size_t batch, std::size_t kvDim) noexcept
{
    return (kvType == compute::KvCacheType::F16) ? totalElems : (batch * (kvDim / 32));
}

/// @brief Checks whether dense Split-K FlashDecoding applies to `params`.
/// @param[in] stage1 Split-K stage-1 kernel.
/// @param[in] combine Split-K combine kernel.
/// @param[in] params Dense GQA attention parameters.
/// @return `true` when Split-K FlashDecoding applies.
/// @throws None (noexcept).
/// @satisfies OCL-003-15
[[nodiscard]] bool canUseGqaSplitK(
    ClKernel stage1, ClKernel combine, const compute::GqaAttentionParams& params) noexcept
{
    return (stage1 != nullptr) && (combine != nullptr) && (params.headDim == 256) && (params.numQHeads <= 64)
        && (params.seqLen >= 128);
}

/// @brief Checks whether the Wave32 RDNA 4 batched GQA kernel applies to `params` (`OCL-005`).
/// @param[in] kernel Wave32 batched GQA kernel handle.
/// @param[in] params Batched GQA attention parameters.
/// @return `true` when `kernel` is available and `headDim` is `128` or `256`.
/// @throws None (noexcept).
/// @satisfies OCL-003-15
[[nodiscard]] bool canUseGqaBatchWave32(ClKernel kernel, const compute::GqaAttentionBatchParams& params) noexcept
{
    return (kernel != nullptr) && ((params.headDim == 128U) || (params.headDim == 256U));
}

/// @brief Checks whether FlashAttention-2 WMMA applies to `params`.
/// @param[in] kernel WMMA flash kernel handle.
/// @param[in] params Batched GQA attention parameters.
/// @return `true` when WMMA FlashAttention-2 applies.
/// @throws None (noexcept).
/// @satisfies OCL-003-15
[[nodiscard]] bool canUseGqaFlashWmma(ClKernel kernel, const compute::GqaAttentionBatchParams& params) noexcept
{
    return params.causal && (kernel != nullptr) && (params.headDim == 256) && (params.batch >= 16);
}

/// @brief Validates GQA head counts, alignment, and scale, returning KV cache row bytes.
/// @param[in] numQHeads Query head count.
/// @param[in] numKVHeads Key/value head count.
/// @param[in] headDim Per-head dimension.
/// @param[in] scale Attention logit scale.
/// @param[in] kvType KV cache quantisation type.
/// @return Non-zero KV row byte size on success, or `compute::ErrorCode`.
/// @throws None (noexcept).
/// @satisfies OCL-003-15
[[nodiscard]] std::expected<std::size_t, compute::ErrorCode> validateGqaRowBytes(std::size_t numQHeads,
    std::size_t numKVHeads, std::size_t headDim, float scale, compute::KvCacheType kvType) noexcept
{
    if (!std::isfinite(scale))
        return std::unexpected(compute::ErrorCode::InvalidParameter);
    if (!validGqaHeads(numQHeads, numKVHeads, headDim, scale) || !validKvHeadAlignment(kvType, headDim))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> kvHeadDim = checkedMul(numKVHeads, headDim);
    const std::size_t rowBytes                 = kvHeadDim ? compute::kvCacheRowBytes(kvType, *kvHeadDim) : 0;
    if (rowBytes == 0)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    return rowBytes;
}

/// @brief Validates batched GQA attention dimensions and computes `(qBytes, kvBytes)`.
/// @param[in] params Batched GQA attention parameters.
/// @return Pair `{qBytes, kvBytes}` on success, or an error code on invalid shape or overflow.
/// @throws None (noexcept).
/// @satisfies OCL-003-15
[[nodiscard]] std::expected<std::pair<std::size_t, std::size_t>, compute::ErrorCode> validateGqaBatchSizes(
    const compute::GqaAttentionBatchParams& params) noexcept
{
    if (params.batch == 0)
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::expected<std::size_t, compute::ErrorCode> rowBytes
        = validateGqaRowBytes(params.numQHeads, params.numKVHeads, params.headDim, params.scale, params.kvType);
    if (!rowBytes)
        return std::unexpected(rowBytes.error());
    if (params.posStart > std::numeric_limits<std::size_t>::max() - params.batch)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    const std::optional<std::size_t> qBytes  = floatBytes3D(params.batch, params.numQHeads, params.headDim);
    const std::optional<std::size_t> kvBytes = checkedMul(params.posStart + params.batch, *rowBytes);
    if (!qBytes || !kvBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    return std::pair<std::size_t, std::size_t> { *qBytes, *kvBytes };
}

} // namespace

std::expected<void, compute::ErrorCode> OpenCLBackend::rope(const compute::RopeParams& params) noexcept
{
    const std::size_t effectiveRotary = (params.rotaryDim == 0) ? params.headDim : params.rotaryDim;
    if (!validRopeShape(params.numHeads, params.headDim, effectiveRotary))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    if (!std::isfinite(params.thetaBase) || (params.thetaBase <= 0.0F))
        return std::unexpected(compute::ErrorCode::InvalidParameter);
    const std::optional<std::size_t> bytes = floatBytes2D(params.numHeads, params.headDim);
    if (!bytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem dBuf = nullptr;
    ClMem sBuf = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.dst, *bytes, &dBuf }, { params.src, *bytes, &sBuf } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kRope, 0, dBuf, sBuf, static_cast<ClUInt>(params.numHeads),
            static_cast<ClUInt>(params.headDim), static_cast<ClUInt>(effectiveRotary),
            static_cast<ClUInt>(params.position), params.thetaBase))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1D(m_kRope, params.numHeads * (params.headDim - (effectiveRotary / 2)));
}

std::expected<void, compute::ErrorCode> OpenCLBackend::ropeBatch(const compute::RopeBatchParams& params) noexcept
{
    const std::size_t effectiveRotary = (params.rotaryDim == 0) ? params.headDim : params.rotaryDim;
    if ((params.batch == 0) || !validRopeShape(params.numHeads, params.headDim, effectiveRotary))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    if (!std::isfinite(params.thetaBase) || (params.thetaBase <= 0.0F))
        return std::unexpected(compute::ErrorCode::InvalidParameter);
    const std::optional<std::size_t> bytes = floatBytes3D(params.batch, params.numHeads, params.headDim);
    if (!bytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem dBuf = nullptr;
    ClMem sBuf = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.dst, *bytes, &dBuf }, { params.src, *bytes, &sBuf } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kRopeBatch, 0, dBuf, sBuf, static_cast<ClUInt>(params.numHeads),
            static_cast<ClUInt>(params.headDim), static_cast<ClUInt>(effectiveRotary),
            static_cast<ClUInt>(params.posStart), params.thetaBase, static_cast<ClUInt>(params.batch)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1D(m_kRopeBatch, params.batch * params.numHeads * (params.headDim - (effectiveRotary / 2)));
}

std::expected<void, compute::ErrorCode> OpenCLBackend::headRmsNormRope(
    const compute::HeadRmsNormRopeParams& params) noexcept
{
    if (!validNormRopeParams(
            { params.numHeads, params.headDim, params.batch, params.ropeDim, params.freqBase, params.eps }))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    if ((params.headDim > 256) || !(m_kHeadRmsNormRope != nullptr)) {
        if (const std::expected<void, compute::ErrorCode> ok = headRmsNorm(
                { params.dst, params.src, params.weight, params.batch * params.numHeads, params.headDim, params.eps });
            !ok)
            return ok;
        return ropeBatch({ params.dst, params.dst, params.numHeads, params.headDim, params.posStart, params.freqBase,
            params.ropeDim, params.batch });
    }
    const std::optional<std::size_t> bytes  = floatBytes3D(params.batch, params.numHeads, params.headDim);
    const std::optional<std::size_t> wBytes = floatBytes(params.headDim);
    if (!bytes || !wBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem dB = nullptr;
    ClMem sB = nullptr;
    ClMem wB = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.dst, *bytes, &dB }, { params.src, *bytes, &sB }, { params.weight, *wBytes, &wB } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kHeadRmsNormRope, 0, dB, sB, wB, static_cast<ClUInt>(params.numHeads),
            static_cast<ClUInt>(params.headDim), static_cast<ClUInt>(params.posStart), params.freqBase,
            static_cast<ClUInt>(params.ropeDim), params.eps))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch2DWithLocal(m_kHeadRmsNormRope, params.numHeads * 64, params.batch, 64, 1);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::qSplitNormRope(
    const compute::QSplitNormRopeParams& params) noexcept
{
    const std::size_t effRope = (params.rotaryDim > 0) ? params.rotaryDim : params.headDim;
    if (!validNormRopeParams({ params.numHeads, params.headDim, params.batch, effRope, params.freqBase, params.eps }))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    if ((params.headDim > 256) || !(m_kQSplitNormRope != nullptr)) {
        return compute::Backend::qSplitNormRope(params);
    }
    const std::optional<std::size_t> qBytes    = floatBytes3D(params.batch, params.numHeads, params.headDim);
    const std::optional<std::size_t> fullBytes = qBytes ? checkedMul(*qBytes, 2) : std::nullopt;
    const std::optional<std::size_t> wBytes    = floatBytes(params.headDim);
    if (!qBytes || !fullBytes || !wBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem qB = nullptr;
    ClMem gB = nullptr;
    ClMem fB = nullptr;
    ClMem wB = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.qOut, *qBytes, &qB }, { params.qGateOut, *qBytes, &gB },
            { params.qFull, *fullBytes, &fB }, { params.qNormWeight, *wBytes, &wB } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kQSplitNormRope, 0, qB, gB, fB, wB, static_cast<ClUInt>(params.numHeads),
            static_cast<ClUInt>(params.headDim), static_cast<ClUInt>(params.posStart), params.freqBase,
            static_cast<ClUInt>(effRope), params.eps))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    const std::size_t local = static_cast<unsigned long>(m_qSplitNormRopeWave32 ? 32 : 64);
    return launch2DWithLocal(m_kQSplitNormRope, params.numHeads * local, params.batch, local, 1);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::kNormRopeKvStore(
    const compute::KNormRopeKvStoreParams& params) noexcept
{
    if (!validNormRopeParams(
            { params.numKVHeads, params.headDim, params.batch, params.ropeDim, params.freqBase, params.eps })
        || !validKvHeadAlignment(params.kvType, params.headDim))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::size_t kvDim = params.numKVHeads * params.headDim;
    if ((params.headDim > 256) || !(m_kKNormRopeKvStore != nullptr)) {
        if (const std::expected<void, compute::ErrorCode> ok
            = headRmsNormRope({ params.kIn, params.kIn, params.kNormWeight, params.numKVHeads, params.headDim,
                params.posStart, params.freqBase, params.ropeDim, params.batch, params.eps });
            !ok)
            return ok;
        return kvCacheAppendBatch({ params.kCache, params.vCache, params.kIn, params.vIn, params.posStart, kvDim,
            params.batch, params.kvType });
    }
    const std::size_t rowBytes                  = compute::kvCacheRowBytes(params.kvType, kvDim);
    const std::optional<std::size_t> cacheBytes = checkedMul(params.posStart + params.batch, rowBytes);
    const std::optional<std::size_t> srcBytes   = floatBytes2D(params.batch, kvDim);
    const std::optional<std::size_t> wBytes     = floatBytes(params.headDim);
    if (!cacheBytes || !srcBytes || !wBytes || (rowBytes == 0))
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem b[5] {};
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.kCache, *cacheBytes, &b[0] },
            { params.vCache, *cacheBytes, &b[1] }, { params.kIn, *srcBytes, &b[2] }, { params.vIn, *srcBytes, &b[3] },
            { params.kNormWeight, *wBytes, &b[4] } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kKNormRopeKvStore, 0, b[0], b[1], b[2], b[3], b[4],
            static_cast<ClUInt>(params.numKVHeads), static_cast<ClUInt>(params.headDim),
            static_cast<ClUInt>(params.posStart), params.freqBase, static_cast<ClUInt>(params.ropeDim), params.eps,
            static_cast<ClUInt>(params.kvType)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch2DWithLocal(m_kKNormRopeKvStore, params.numKVHeads * 256, params.batch, 256, 1);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::kvCacheAppend(
    const compute::KvCacheAppendParams& params) noexcept
{
    if (params.kvDim == 0)
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::size_t rowBytes = compute::kvCacheRowBytes(params.kvType, params.kvDim);
    if (rowBytes == 0)
        return std::unexpected(compute::ErrorCode::InvalidShape);
    if (params.position == std::numeric_limits<std::size_t>::max())
        return std::unexpected(compute::ErrorCode::InvalidSize);
    const std::optional<std::size_t> cacheBytes = checkedMul(params.position + 1, rowBytes);
    const std::optional<std::size_t> srcBytes   = floatBytes(params.kvDim);
    if (!cacheBytes || !srcBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem b[4] {};
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.kCache, *cacheBytes, &b[0] }, { params.vCache, *cacheBytes, &b[1] },
            { params.kSrc, *srcBytes, &b[2] }, { params.vSrc, *srcBytes, &b[3] } });
        !ok)
        return ok;
    const ClUInt pos = static_cast<ClUInt>(params.position);
    const ClUInt dim = static_cast<ClUInt>(params.kvDim);
    if (params.kvType == compute::KvCacheType::F32) {
        if (!detail::setArgs(m_lib.api(), m_kKvCacheAppend, 0, b[0], b[1], b[2], b[3], pos, dim))
            return std::unexpected(compute::ErrorCode::BackendFailure);
        return launch1D(m_kKvCacheAppend, params.kvDim);
    }
    if (!detail::setArgs(m_lib.api(), m_kKvCacheAppendQuant, 0, b[0], b[1], b[2], b[3], pos, dim,
            static_cast<ClUInt>(params.kvType)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    const std::size_t workItems = (params.kvType == compute::KvCacheType::F16) ? params.kvDim : (params.kvDim / 32);
    return launch1D(m_kKvCacheAppendQuant, workItems);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::kvCacheAppendBatch(
    const compute::KvCacheAppendBatchParams& params) noexcept
{
    if ((params.kvDim == 0) || (params.batch == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::size_t rowBytes = compute::kvCacheRowBytes(params.kvType, params.kvDim);
    if (rowBytes == 0)
        return std::unexpected(compute::ErrorCode::InvalidShape);
    if (params.posStart > std::numeric_limits<std::size_t>::max() - params.batch)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    const std::optional<std::size_t> srcElems   = checkedMul(params.batch, params.kvDim);
    const std::optional<std::size_t> cacheBytes = checkedMul(params.posStart + params.batch, rowBytes);
    const std::optional<std::size_t> srcBytes   = srcElems ? floatBytes(*srcElems) : std::nullopt;
    if (!cacheBytes || !srcBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem b[4] {};
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.kCache, *cacheBytes, &b[0] }, { params.vCache, *cacheBytes, &b[1] },
            { params.kSrc, *srcBytes, &b[2] }, { params.vSrc, *srcBytes, &b[3] } });
        !ok)
        return ok;
    const ClUInt ps     = static_cast<ClUInt>(params.posStart);
    const ClUInt dim    = static_cast<ClUInt>(params.kvDim);
    const ClUInt batchU = static_cast<ClUInt>(params.batch);
    if (params.kvType == compute::KvCacheType::F32) {
        if (!detail::setArgs(m_lib.api(), m_kKvCacheAppendBatch, 0, b[0], b[1], b[2], b[3], ps, dim, batchU))
            return std::unexpected(compute::ErrorCode::BackendFailure);
        return launch1D(m_kKvCacheAppendBatch, *srcElems);
    }
    if (!detail::setArgs(m_lib.api(), m_kKvCacheAppendBatchQuant, 0, b[0], b[1], b[2], b[3], ps, dim, batchU,
            static_cast<ClUInt>(params.kvType)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1D(m_kKvCacheAppendBatchQuant, kvQuantWorkItems(params.kvType, *srcElems, params.batch, params.kvDim));
}

std::expected<void, compute::ErrorCode> OpenCLBackend::gqaAttention(const compute::GqaAttentionParams& params)
{
    if (params.seqLen == 0)
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::expected<std::size_t, compute::ErrorCode> rowBytes
        = validateGqaRowBytes(params.numQHeads, params.numKVHeads, params.headDim, params.scale, params.kvType);
    if (!rowBytes)
        return std::unexpected(rowBytes.error());
    const std::optional<std::size_t> qBytes  = floatBytes2D(params.numQHeads, params.headDim);
    const std::optional<std::size_t> kvBytes = checkedMul(params.seqLen, *rowBytes);
    if (!qBytes || !kvBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem b[4] {};
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.out, *qBytes, &b[0] },
            { params.q, *qBytes, &b[1] }, { params.kCache, *kvBytes, &b[2] }, { params.vCache, *kvBytes, &b[3] } });
        !ok)
        return ok;
    const ClUInt nqh  = static_cast<ClUInt>(params.numQHeads);
    const ClUInt nkvh = static_cast<ClUInt>(params.numKVHeads);
    const ClUInt sl   = static_cast<ClUInt>(params.seqLen);
    const ClUInt kvt  = static_cast<ClUInt>(params.kvType);
    if (canUseGqaSplitK(m_kGqaSplitKStage1, m_kGqaSplitKCombine, params)) {
        const ClUInt maxSplitK       = std::min<ClUInt>(64U, static_cast<ClUInt>(1024U / params.numQHeads));
        const ClUInt splitK          = std::clamp<ClUInt>(static_cast<ClUInt>(params.seqLen / 128U), 1U, maxSplitK);
        const std::size_t groupSize  = params.numQHeads / params.numKVHeads;
        const std::size_t localWaves = (groupSize <= 8) ? groupSize : 1;
        if (!detail::setArgs(m_lib.api(), m_kGqaSplitKStage1, 0, m_gqaPartialOut, m_gqaPartialMax, m_gqaPartialDenom,
                b[1], b[2], b[3], nqh, nkvh, sl, splitK, params.scale, kvt))
            return std::unexpected(compute::ErrorCode::BackendFailure);
        if (const std::expected<void, compute::ErrorCode> ok
            = launch2DWithLocal(m_kGqaSplitKStage1, params.numQHeads * 32, splitK, localWaves * 32, 1);
            !ok)
            return ok;
        if (!detail::setArgs(m_lib.api(), m_kGqaSplitKCombine, 0, b[0], m_gqaPartialOut, m_gqaPartialMax,
                m_gqaPartialDenom, nqh, splitK))
            return std::unexpected(compute::ErrorCode::BackendFailure);
        return launch1DWithLocal(m_kGqaSplitKCombine, params.numQHeads * 32, 32);
    }
    if (!detail::setArgs(m_lib.api(), m_kGqaAttention, 0, b[0], b[1], b[2], b[3], nqh, nkvh,
            static_cast<ClUInt>(params.headDim), sl, params.scale, kvt))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1DWithLocal(m_kGqaAttention, params.numQHeads * 64, 64);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::gqaAttentionBatch(const compute::GqaAttentionBatchParams& params)
{
    const std::expected<std::pair<std::size_t, std::size_t>, compute::ErrorCode> sizes = validateGqaBatchSizes(params);
    if (!sizes)
        return std::unexpected(sizes.error());
    ClMem b[4] {};
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.out, sizes->first, &b[0] }, { params.q, sizes->first, &b[1] },
            { params.kCache, sizes->second, &b[2] }, { params.vCache, sizes->second, &b[3] } });
        !ok)
        return ok;
    const ClUInt nqh  = static_cast<ClUInt>(params.numQHeads);
    const ClUInt nkvh = static_cast<ClUInt>(params.numKVHeads);
    const ClUInt hd   = static_cast<ClUInt>(params.headDim);
    const ClUInt ps   = static_cast<ClUInt>(params.posStart);
    const ClUInt kvt  = static_cast<ClUInt>(params.kvType);
    if (canUseGqaFlashWmma(m_kGqaFlashWmma256RDNA4, params)) {
        if (!detail::setArgs(m_lib.api(), m_kGqaFlashWmma256RDNA4, 0, b[0], b[1], b[2], b[3], nqh, nkvh, hd, ps,
                params.scale, kvt, static_cast<ClUInt>(params.batch)))
            return std::unexpected(compute::ErrorCode::BackendFailure);
        return launch2DWithLocal(m_kGqaFlashWmma256RDNA4, params.numQHeads * 128, (params.batch + 31U) / 32U, 128, 1);
    }
    const bool useWave32       = canUseGqaBatchWave32(m_kGqaBatchRDNA4, params);
    const ClKernel batchKernel = useWave32 ? m_kGqaBatchRDNA4 : m_kGqaAttentionBatch;
    const std::size_t local0   = useWave32 ? 32U : 64U;
    if (!detail::setArgs(m_lib.api(), batchKernel, 0, b[0], b[1], b[2], b[3], nqh, nkvh, hd, ps, params.scale, kvt,
            static_cast<ClUInt>(params.batch), static_cast<ClUInt>(params.causal)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch2DWithLocal(batchKernel, params.numQHeads * local0, params.batch, local0, 1U);
}

} // namespace opencl
