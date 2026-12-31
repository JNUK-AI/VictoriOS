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

/// @brief Selects the active CPU kernel dispatch tier from user options and host CPUID.
/// @param[in] options Requested kernel profile and override string.
/// @return Resolved `CpuKernelTier`.
/// @throws None (noexcept).
/// @satisfies COMP-001-07
[[nodiscard]] CpuKernelTier selectKernelTier(const CpuOptions& options) noexcept
{
    if ((options.profile == KernelProfile::Generic) || (options.profileOverride == "generic")) {
        return CpuKernelTier::Generic;
    }
    if (options.profileOverride == "x86_64/generic") {
        return x86_64::generic::isAvailable() ? CpuKernelTier::X8664Generic : CpuKernelTier::Generic;
    }
    if (amd::zen3::isAvailable()) {
        return CpuKernelTier::AmdZen3;
    }
    if (x86_64::generic::isAvailable()) {
        return CpuKernelTier::X8664Generic;
    }
    return CpuKernelTier::Generic;
}

/// @brief Runs per-head RMSNorm multiplied by `sigmoid(gate)`.
/// @param[out] dP Output float pointer.
/// @param[in] sP Input float pointer.
/// @param[in] gP Gate float pointer (offset applied).
/// @param[in] wP Per-head weight float pointer.
/// @param[in] params Head count, head dimension, and epsilon.
/// @throws None (noexcept).
/// @satisfies COMP-001-07
void runHeadRmsNormSigmoidMul(
    float* dP, const float* sP, const float* gP, const float* wP, const HeadRmsNormSigmoidMulParams& params) noexcept
{
    const bool strided = (params.gateRowStride > 0U) && (params.headsPerToken > 0U);
    for (std::size_t h = 0; h < params.numHeads; ++h) {
        const std::size_t base  = h * params.headDim;
        const std::size_t gBase = strided
            ? ((h / params.headsPerToken) * params.gateRowStride + (h % params.headsPerToken) * params.headDim)
            : base;
        float sumSq             = 0.0F;
        for (std::size_t i = 0; i < params.headDim; ++i) {
            const float v = sP[base + i];
            sumSq += v * v;
        }
        const float invRms = 1.0F / std::sqrt(sumSq / static_cast<float>(params.headDim) + params.eps);
        for (std::size_t i = 0; i < params.headDim; ++i) {
            const float sig = 1.0F / (1.0F + std::exp(-gP[gBase + i]));
            dP[base + i]    = sP[base + i] * invRms * wP[i] * sig;
        }
    }
}

/// @brief Runs grouped RMSNorm over `params.groups` contiguous groups.
/// @param[out] outP Output float pointer.
/// @param[in] xP Input float pointer.
/// @param[in] wP Weight float pointer.
/// @param[in] params Group dimensions, broadcast flag, and epsilon.
/// @throws None (noexcept).
/// @satisfies COMP-001-07
void runGroupedRmsNorm(float* outP, const float* xP, const float* wP, const GroupedRmsNormParams& params) noexcept
{
    const std::size_t wrapGroups = (params.weightGroups > 0) ? params.weightGroups : params.groups;
    for (std::size_t g = 0; g < params.groups; ++g) {
        const std::size_t base  = g * params.groupSize;
        const std::size_t wBase = params.weightBroadcast ? 0 : ((g % wrapGroups) * params.groupSize);
        float sumSq             = 0.0F;
        for (std::size_t i = 0; i < params.groupSize; ++i) {
            sumSq += xP[base + i] * xP[base + i];
        }
        const float inv = 1.0F / std::sqrt(sumSq / static_cast<float>(params.groupSize) + params.eps);
        for (std::size_t i = 0; i < params.groupSize; ++i) {
            outP[base + i] = xP[base + i] * inv * wP[wBase + i];
        }
    }
}

} // namespace

void CpuBackend::PoolDeleter::operator()(const PoolHolder* ptr) const noexcept
{
    // misra-cpp23-exempt: MISRA-M23-004 (std-expected) - PIMPL deleter for std::unique_ptr
    delete ptr;
}

void CpuBackend::init(CpuOptions options)
{
    m_tier = selectKernelTier(options);

    switch (m_tier) {
    case CpuKernelTier::AmdZen3:
        // misra-cpp23-exempt: MISRA-M23-004 (std-expected) - PIMPL allocation owned by std::unique_ptr
        m_pool.reset(new PoolHolder(options.numThreads));
        m_info = BackendInfo { .kind = BackendKind::CpuReference,
            .name                    = "cpu-amd-zen3",
            .deviceName              = "AMD Zen 3 (AVX2 + FMA3 + F16C)",
            .kernelProfile           = "amd/zen3" };
        break;
    case CpuKernelTier::X8664Generic:
        // misra-cpp23-exempt: MISRA-M23-004 (std-expected) - PIMPL allocation owned by std::unique_ptr
        m_pool.reset(new PoolHolder(options.numThreads));
        m_info = BackendInfo { .kind = BackendKind::CpuReference,
            .name                    = "cpu-x86_64-generic",
            .deviceName              = "x86-64 Generic Baseline (SSE2)",
            .kernelProfile           = "x86_64/generic" };
        break;
    case CpuKernelTier::Generic:
        m_info = BackendInfo { .kind = BackendKind::CpuReference,
            .name                    = "cpu-generic",
            .deviceName              = "ISO C++23 Portable CPU Reference",
            .kernelProfile           = "generic" };
        break;
    default:
        break;
    }
}

void CpuBackend::shutdown() noexcept
{
    m_pool.reset();
}

std::expected<std::vector<std::byte>*, ErrorCode> CpuBackend::requireMutable(
    BufferId id, std::size_t requiredBytes) noexcept
{
    if (id == invalidBufferId)
        return std::unexpected(ErrorCode::InvalidBuffer);
    const std::unordered_map<std::uint64_t, std::vector<std::byte>>::iterator it = m_buffers.find(id.value);
    if (it == m_buffers.end())
        return std::unexpected(ErrorCode::InvalidBuffer);
    if (it->second.size() < requiredBytes)
        return std::unexpected(ErrorCode::OutOfBounds);
    return &it->second;
}

std::expected<const std::vector<std::byte>*, ErrorCode> CpuBackend::requireConst(
    BufferId id, std::size_t requiredBytes) const noexcept
{
    if (id == invalidBufferId)
        return std::unexpected(ErrorCode::InvalidBuffer);
    const std::unordered_map<std::uint64_t, std::vector<std::byte>>::const_iterator it = m_buffers.find(id.value);
    if (it == m_buffers.end())
        return std::unexpected(ErrorCode::InvalidBuffer);
    if (it->second.size() < requiredBytes)
        return std::unexpected(ErrorCode::OutOfBounds);
    return &it->second;
}

std::expected<BufferId, ErrorCode> CpuBackend::allocate(std::size_t byteSize)
{
    if (byteSize == 0)
        return std::unexpected(ErrorCode::InvalidSize);
    const std::uint64_t id = m_nextId++;
    m_buffers.emplace(id, std::vector<std::byte>(byteSize, std::byte { 0 }));
    return BufferId { id };
}

// misra-cpp23-exempt: MISRA-M23-004 (std-expected) - virtual buffer free method returns std::expected
std::expected<void, ErrorCode> CpuBackend::free(BufferId id) noexcept
{
    if (id == invalidBufferId)
        return std::unexpected(ErrorCode::InvalidBuffer);
    const std::size_t erased = m_buffers.erase(id.value);
    if (erased == 0)
        return std::unexpected(ErrorCode::InvalidBuffer);
    return {};
}

std::expected<std::size_t, ErrorCode> CpuBackend::bufferSize(BufferId id) const noexcept
{
    if (id == invalidBufferId)
        return std::unexpected(ErrorCode::InvalidBuffer);
    const std::unordered_map<std::uint64_t, std::vector<std::byte>>::const_iterator it = m_buffers.find(id.value);
    if (it == m_buffers.end())
        return std::unexpected(ErrorCode::InvalidBuffer);
    return it->second.size();
}

std::expected<void, ErrorCode> CpuBackend::upload(
    BufferId dst, std::span<const std::byte> src, std::size_t dstOffset) noexcept
{
    if (src.size() > std::numeric_limits<std::size_t>::max() - dstOffset)
        return std::unexpected(ErrorCode::OutOfBounds);
    const detail::MutBufRes dstBuf = requireMutable(dst, dstOffset + src.size());
    if (!dstBuf)
        return std::unexpected(dstBuf.error());
    if (!src.empty())
        std::memcpy((*dstBuf)->data() + dstOffset, src.data(), src.size());
    return {};
}

std::expected<void, ErrorCode> CpuBackend::download(
    BufferId src, std::span<std::byte> dst, std::size_t srcOffset) const noexcept
{
    if (dst.size() > std::numeric_limits<std::size_t>::max() - srcOffset)
        return std::unexpected(ErrorCode::OutOfBounds);
    const detail::ConstBufRes srcBuf = requireConst(src, srcOffset + dst.size());
    if (!srcBuf)
        return std::unexpected(srcBuf.error());
    if (!dst.empty())
        std::memcpy(dst.data(), (*srcBuf)->data() + srcOffset, dst.size());
    return {};
}

std::expected<void, ErrorCode> CpuBackend::add(BufferId dst, BufferId a, BufferId b, std::size_t count) noexcept
{
    if (count == 0)
        return std::unexpected(ErrorCode::InvalidShape);
    const std::optional<std::size_t> bytes = detail::floatBytes(count);
    if (!bytes)
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dstBuf = requireMutable(dst, *bytes);
    const detail::ConstBufRes aBuf = requireConst(a, *bytes);
    const detail::ConstBufRes bBuf = requireConst(b, *bytes);
    if (!dstBuf)
        return std::unexpected(dstBuf.error());
    if (!aBuf)
        return std::unexpected(aBuf.error());
    if (!bBuf)
        return std::unexpected(bBuf.error());
    generic::add(**dstBuf, **aBuf, **bBuf, count);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::rmsNorm(
    BufferId dst, BufferId x, BufferId weight, std::size_t count, float eps) noexcept
{
    if (count == 0)
        return std::unexpected(ErrorCode::InvalidShape);
    if (!(eps > 0.0F) || !std::isfinite(eps))
        return std::unexpected(ErrorCode::InvalidParameter);
    const std::optional<std::size_t> bytes = detail::floatBytes(count);
    if (!bytes)
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dstBuf = requireMutable(dst, *bytes);
    const detail::ConstBufRes xBuf = requireConst(x, *bytes);
    const detail::ConstBufRes wBuf = requireConst(weight, *bytes);
    if (!dstBuf)
        return std::unexpected(dstBuf.error());
    if (!xBuf)
        return std::unexpected(xBuf.error());
    if (!wBuf)
        return std::unexpected(wBuf.error());
    switch (m_tier) {
    case CpuKernelTier::AmdZen3:
        amd::zen3::rmsNorm(**dstBuf, **xBuf, **wBuf, count, eps);
        break;
    case CpuKernelTier::X8664Generic:
        x86_64::generic::rmsNorm(**dstBuf, **xBuf, **wBuf, count, eps);
        break;
    case CpuKernelTier::Generic:
        generic::rmsNorm(**dstBuf, **xBuf, **wBuf, count, eps);
        break;
    default:
        break;
    }
    return {};
}

std::expected<void, ErrorCode> CpuBackend::siluMul(BufferId dst, BufferId gate, BufferId up, std::size_t count) noexcept
{
    if (count == 0)
        return std::unexpected(ErrorCode::InvalidShape);
    const std::optional<std::size_t> bytes = detail::floatBytes(count);
    if (!bytes)
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dstBuf = requireMutable(dst, *bytes);
    const detail::ConstBufRes gBuf = requireConst(gate, *bytes);
    const detail::ConstBufRes uBuf = requireConst(up, *bytes);
    if (!dstBuf)
        return std::unexpected(dstBuf.error());
    if (!gBuf)
        return std::unexpected(gBuf.error());
    if (!uBuf)
        return std::unexpected(uBuf.error());
    if (m_tier == CpuKernelTier::AmdZen3)
        amd::zen3::siluMul(m_pool->pool, **dstBuf, **gBuf, **uBuf, count);
    else
        generic::siluMul(**dstBuf, **gBuf, **uBuf, count);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::softmax(BufferId dst, BufferId x, std::size_t count) noexcept
{
    if (count == 0)
        return std::unexpected(ErrorCode::InvalidShape);
    const std::optional<std::size_t> bytes = detail::floatBytes(count);
    if (!bytes)
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dstBuf = requireMutable(dst, *bytes);
    const detail::ConstBufRes xBuf = requireConst(x, *bytes);
    if (!dstBuf)
        return std::unexpected(dstBuf.error());
    if (!xBuf)
        return std::unexpected(xBuf.error());
    generic::softmax(**dstBuf, **xBuf, count);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::rope(const RopeParams& params) noexcept
{
    BufferId dst          = params.dst;
    BufferId src          = params.src;
    std::size_t numHeads  = params.numHeads;
    std::size_t headDim   = params.headDim;
    std::size_t position  = params.position;
    float thetaBase       = params.thetaBase;
    std::size_t rotaryDim = params.rotaryDim;
    if (rotaryDim == 0)
        rotaryDim = headDim;
    if ((numHeads == 0) || (headDim == 0) || (rotaryDim > headDim) || ((rotaryDim % 2) != 0))
        return std::unexpected(ErrorCode::InvalidShape);
    if (!(thetaBase > 0.0F) || !std::isfinite(thetaBase))
        return std::unexpected(ErrorCode::InvalidParameter);
    const std::optional<std::size_t> total = detail::checkedMul(numHeads, headDim);
    if (!total)
        return std::unexpected(ErrorCode::InvalidSize);
    const std::optional<std::size_t> bytes = detail::floatBytes(*total);
    if (!bytes)
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dstBuf   = requireMutable(dst, *bytes);
    const detail::ConstBufRes srcBuf = requireConst(src, *bytes);
    if (!dstBuf)
        return std::unexpected(dstBuf.error());
    if (!srcBuf)
        return std::unexpected(srcBuf.error());
    generic::rope({ **dstBuf, **srcBuf, numHeads, headDim, position, thetaBase, rotaryDim });
    return {};
}

std::expected<void, ErrorCode> CpuBackend::splitInterleaved(
    BufferId firstOut, BufferId secondOut, BufferId src, std::size_t numGroups, std::size_t halfWidth) noexcept
{
    if ((numGroups == 0) || (halfWidth == 0))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::optional<std::size_t> halfElems = detail::checkedMul(numGroups, halfWidth);
    const std::optional<std::size_t> srcElems  = halfElems ? detail::checkedMul(*halfElems, 2) : std::nullopt;
    if (!halfElems || !srcElems)
        return std::unexpected(ErrorCode::InvalidSize);
    const std::optional<std::size_t> hBytes = detail::floatBytes(*halfElems);
    const std::optional<std::size_t> sBytes = detail::floatBytes(*srcElems);
    if (!hBytes || !sBytes)
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes fBuf    = requireMutable(firstOut, *hBytes);
    const detail::MutBufRes sOutBuf = requireMutable(secondOut, *hBytes);
    const detail::ConstBufRes inBuf = requireConst(src, *sBytes);
    if (!fBuf)
        return std::unexpected(fBuf.error());
    if (!sOutBuf)
        return std::unexpected(sOutBuf.error());
    if (!inBuf)
        return std::unexpected(inBuf.error());
    generic::qwen::qwen35::splitInterleaved(**fBuf, **sOutBuf, **inBuf, numGroups, halfWidth);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::headRmsNorm(const HeadRmsNormParams& params) noexcept
{
    BufferId dst         = params.dst;
    BufferId src         = params.src;
    BufferId weight      = params.weight;
    std::size_t numHeads = params.numHeads;
    std::size_t headDim  = params.headDim;
    float eps            = params.eps;
    if ((numHeads == 0) || (headDim == 0))
        return std::unexpected(ErrorCode::InvalidShape);
    if (!(eps > 0.0F) || !std::isfinite(eps))
        return std::unexpected(ErrorCode::InvalidParameter);
    const std::optional<std::size_t> total = detail::checkedMul(numHeads, headDim);
    if (!total)
        return std::unexpected(ErrorCode::InvalidSize);
    const std::optional<std::size_t> bytes  = detail::floatBytes(*total);
    const std::optional<std::size_t> wBytes = detail::floatBytes(headDim);
    if (!bytes || !wBytes)
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dBuf   = requireMutable(dst, *bytes);
    const detail::ConstBufRes sBuf = requireConst(src, *bytes);
    const detail::ConstBufRes wBuf = requireConst(weight, *wBytes);
    if (!dBuf)
        return std::unexpected(dBuf.error());
    if (!sBuf)
        return std::unexpected(sBuf.error());
    if (!wBuf)
        return std::unexpected(wBuf.error());
    if (m_tier == CpuKernelTier::AmdZen3)
        amd::zen3::headRmsNorm(m_pool->pool, { **dBuf, **sBuf, **wBuf, numHeads, headDim, eps });
    else
        generic::qwen::qwen35::headRmsNorm({ **dBuf, **sBuf, **wBuf, numHeads, headDim, eps });
    return {};
}

std::expected<void, ErrorCode> CpuBackend::sigmoidMul(
    BufferId dst, BufferId src, BufferId gate, std::size_t count) noexcept
{
    if (count == 0)
        return std::unexpected(ErrorCode::InvalidShape);
    const std::optional<std::size_t> bytes = detail::floatBytes(count);
    if (!bytes)
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dBuf   = requireMutable(dst, *bytes);
    const detail::ConstBufRes sBuf = requireConst(src, *bytes);
    const detail::ConstBufRes gBuf = requireConst(gate, *bytes);
    if (!dBuf)
        return std::unexpected(dBuf.error());
    if (!sBuf)
        return std::unexpected(sBuf.error());
    if (!gBuf)
        return std::unexpected(gBuf.error());
    generic::qwen::qwen35::sigmoidMul(**dBuf, **sBuf, **gBuf, count);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::addRmsNorm(const AddRmsNormParams& params) noexcept
{
    BufferId normOut  = params.normOut;
    BufferId xInOut   = params.xInOut;
    BufferId residual = params.residual;
    BufferId weight   = params.weight;
    std::size_t count = params.count;
    float eps         = params.eps;
    if (count == 0)
        return std::unexpected(ErrorCode::InvalidShape);
    if (!(eps > 0.0F) || !std::isfinite(eps))
        return std::unexpected(ErrorCode::InvalidParameter);
    const std::optional<std::size_t> bytes = detail::floatBytes(count);
    if (!bytes)
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes nBuf   = requireMutable(normOut, *bytes);
    const detail::MutBufRes rBuf   = requireMutable(xInOut, *bytes);
    const detail::ConstBufRes dBuf = requireConst(residual, *bytes);
    const detail::ConstBufRes wBuf = requireConst(weight, *bytes);
    if (!rBuf)
        return std::unexpected(rBuf.error());
    if (!nBuf)
        return std::unexpected(nBuf.error());
    if (!dBuf)
        return std::unexpected(dBuf.error());
    if (!wBuf)
        return std::unexpected(wBuf.error());
    generic::qwen::qwen35::addRmsNorm({ **rBuf, **nBuf, **dBuf, **wBuf, count, eps });
    return {};
}

std::expected<void, ErrorCode> CpuBackend::headRmsNormSigmoidMul(const HeadRmsNormSigmoidMulParams& params) noexcept
{
    if (detail::anyZero({ params.numHeads, params.headDim })) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    if (!detail::isValidPositiveFloat(params.eps)) {
        return std::unexpected(ErrorCode::InvalidParameter);
    }
    const std::optional<std::size_t> elems = detail::checkedMul(params.numHeads, params.headDim);
    if (!elems || (params.gateOffset > std::numeric_limits<std::size_t>::max() - *elems)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const bool strided = (params.gateRowStride > 0U) && (params.headsPerToken > 0U);
    if (strided && ((params.numHeads % params.headsPerToken) != 0U)) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    const std::size_t gElems = strided ? (((params.numHeads / params.headsPerToken) - 1U) * params.gateRowStride
                                             + params.headsPerToken * params.headDim)
                                       : *elems;
    const std::optional<std::size_t> sBytes = detail::floatBytes(*elems);
    const std::optional<std::size_t> gBytes = detail::floatBytes(params.gateOffset + gElems);
    const std::optional<std::size_t> wBytes = detail::floatBytes(params.headDim);
    if (!detail::allPresent(sBytes, gBytes, wBytes)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes dBuf   = requireMutable(params.dst, *sBytes);
    const detail::ConstBufRes sBuf = requireConst(params.src, *sBytes);
    const detail::ConstBufRes gBuf = requireConst(params.gate, *gBytes);
    const detail::ConstBufRes wBuf = requireConst(params.weight, *wBytes);
    if (detail::firstError(dBuf, sBuf, gBuf, wBuf)) {
        return std::unexpected(ErrorCode::InvalidBuffer);
    }
    auto* dP       = static_cast<float*>(static_cast<void*>((*dBuf)->data()));
    const auto* sP = static_cast<const float*>(static_cast<const void*>((*sBuf)->data()));
    const auto* gP = static_cast<const float*>(static_cast<const void*>((*gBuf)->data())) + params.gateOffset;
    const auto* wP = static_cast<const float*>(static_cast<const void*>((*wBuf)->data()));
    runHeadRmsNormSigmoidMul(dP, sP, gP, wP, params);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::copyFloatSlice(
    BufferId dst, BufferId src, std::size_t srcOffset, std::size_t count) noexcept
{
    if (count == 0)
        return std::unexpected(ErrorCode::InvalidShape);
    if (count > std::numeric_limits<std::size_t>::max() - srcOffset)
        return std::unexpected(ErrorCode::OutOfBounds);
    const std::optional<std::size_t> dBytes = detail::floatBytes(count);
    const std::optional<std::size_t> sBytes = detail::floatBytes(srcOffset + count);
    if (!dBytes || !sBytes)
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dBuf   = requireMutable(dst, *dBytes);
    const detail::ConstBufRes sBuf = requireConst(src, *sBytes);
    if (!dBuf)
        return std::unexpected(dBuf.error());
    if (!sBuf)
        return std::unexpected(sBuf.error());
    generic::copyFloatSlice(**dBuf, **sBuf, srcOffset, count);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::rmsNormBatch(const RmsNormBatchParams& params) noexcept
{
    if (detail::anyZero({ params.count, params.batch })) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    if (!detail::isValidPositiveFloat(params.eps)) {
        return std::unexpected(ErrorCode::InvalidParameter);
    }
    const std::optional<std::size_t> bytes  = detail::floatBytesMul(params.batch, params.count);
    const std::optional<std::size_t> wBytes = detail::floatBytes(params.count);
    if (!detail::allPresent(bytes, wBytes)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes dBuf       = requireMutable(params.dst, *bytes);
    const detail::ConstBufRes xBuf     = requireConst(params.x, *bytes);
    const detail::ConstBufRes wBuf     = requireConst(params.weight, *wBytes);
    const std::optional<ErrorCode> err = detail::firstError(dBuf, xBuf, wBuf);
    if (err) {
        return std::unexpected(*err);
    }
    const ::generic::RmsNormBatchArgs args { **dBuf, **xBuf, **wBuf, params.count, params.eps, params.batch };
    if (m_tier == CpuKernelTier::AmdZen3) {
        amd::zen3::rmsNormBatch(m_pool->pool, args);
    } else if (m_tier == CpuKernelTier::X8664Generic) {
        x86_64::generic::rmsNormBatch(m_pool->pool, args);
    } else {
        generic::rmsNormBatch(args);
    }
    return {};
}

std::expected<void, ErrorCode> CpuBackend::addRmsNormBatch(const AddRmsNormBatchParams& params) noexcept
{
    BufferId normOut  = params.normOut;
    BufferId xInOut   = params.xInOut;
    BufferId residual = params.residual;
    BufferId weight   = params.weight;
    std::size_t count = params.count;
    std::size_t batch = params.batch;
    float eps         = params.eps;
    if ((count == 0) || (batch == 0))
        return std::unexpected(ErrorCode::InvalidShape);
    if (!(eps > 0.0F) || !std::isfinite(eps))
        return std::unexpected(ErrorCode::InvalidParameter);
    const std::optional<std::size_t> total  = detail::checkedMul(batch, count);
    const std::optional<std::size_t> bytes  = total ? detail::floatBytes(*total) : std::nullopt;
    const std::optional<std::size_t> wBytes = detail::floatBytes(count);
    if (!bytes || !wBytes)
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes nBuf       = requireMutable(normOut, *bytes);
    const detail::MutBufRes rBuf       = requireMutable(xInOut, *bytes);
    const detail::ConstBufRes dBuf     = requireConst(residual, *bytes);
    const detail::ConstBufRes wBuf     = requireConst(weight, *wBytes);
    const std::optional<ErrorCode> err = detail::firstError(rBuf, nBuf, dBuf, wBuf);
    if (err) {
        return std::unexpected(*err);
    }
    if (m_tier == CpuKernelTier::AmdZen3)
        amd::zen3::addRmsNormBatch(m_pool->pool, { **rBuf, **nBuf, **dBuf, **wBuf, count, eps, batch });
    else
        generic::qwen::qwen35::addRmsNormBatch({ **rBuf, **nBuf, **dBuf, **wBuf, count, eps, batch });
    return {};
}

std::expected<void, ErrorCode> CpuBackend::ropeBatch(const RopeBatchParams& params) noexcept
{
    const std::size_t rotaryDim = (params.rotaryDim == 0) ? params.headDim : params.rotaryDim;
    if (detail::anyZero({ params.numHeads, params.headDim, params.batch }) || (rotaryDim > params.headDim)
        || ((rotaryDim % 2) != 0)) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    if (!detail::isValidPositiveFloat(params.thetaBase)) {
        return std::unexpected(ErrorCode::InvalidParameter);
    }
    const std::optional<std::size_t> bytes = detail::floatBytesMul3(params.batch, params.numHeads, params.headDim);
    if (!bytes) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes dBuf       = requireMutable(params.dst, *bytes);
    const detail::ConstBufRes sBuf     = requireConst(params.src, *bytes);
    const std::optional<ErrorCode> err = detail::firstError(dBuf, sBuf);
    if (err) {
        return std::unexpected(*err);
    }
    if (m_tier == CpuKernelTier::AmdZen3)
        amd::zen3::ropeBatch(m_pool->pool,
            { **dBuf, **sBuf, params.numHeads, params.headDim, params.posStart, params.batch, params.thetaBase,
                rotaryDim });
    else
        generic::ropeBatch({ **dBuf, **sBuf, params.numHeads, params.headDim, params.posStart, params.batch,
            params.thetaBase, rotaryDim });
    return {};
}

std::expected<void, ErrorCode> CpuBackend::copyBuffer(
    BufferId dst, BufferId src, std::size_t byteCount, std::size_t dstOffset, std::size_t srcOffset) noexcept
{
    if (byteCount == 0)
        return std::unexpected(ErrorCode::InvalidShape);
    if ((byteCount > std::numeric_limits<std::size_t>::max() - dstOffset)
        || (byteCount > std::numeric_limits<std::size_t>::max() - srcOffset)) {
        return std::unexpected(ErrorCode::OutOfBounds);
    }
    const detail::MutBufRes dBuf   = requireMutable(dst, dstOffset + byteCount);
    const detail::ConstBufRes sBuf = requireConst(src, srcOffset + byteCount);
    if (!dBuf)
        return std::unexpected(dBuf.error());
    if (!sBuf)
        return std::unexpected(sBuf.error());
    std::memmove((*dBuf)->data() + dstOffset, (*sBuf)->data() + srcOffset, byteCount);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::groupedRmsNorm(const GroupedRmsNormParams& params) noexcept
{
    if (detail::anyZero({ params.groups, params.groupSize })) {
        return std::unexpected(ErrorCode::InvalidShape);
    }
    if (!detail::isValidPositiveFloat(params.eps)) {
        return std::unexpected(ErrorCode::InvalidParameter);
    }
    const std::size_t wrapGroups           = (params.weightGroups > 0) ? params.weightGroups : params.groups;
    const std::optional<std::size_t> bytes = detail::floatBytesMul(params.groups, params.groupSize);
    const std::optional<std::size_t> wBytes
        = detail::floatBytesMul(params.weightBroadcast ? 1 : wrapGroups, params.groupSize);
    if (!detail::allPresent(bytes, wBytes)) {
        return std::unexpected(ErrorCode::InvalidSize);
    }
    const detail::MutBufRes dB         = requireMutable(params.dst, *bytes);
    const detail::ConstBufRes xB       = requireConst(params.x, *bytes);
    const detail::ConstBufRes wB       = requireConst(params.weight, *wBytes);
    const std::optional<ErrorCode> err = detail::firstError(dB, xB, wB);
    if (err) {
        return std::unexpected(*err);
    }
    runGroupedRmsNorm(static_cast<float*>(static_cast<void*>((*dB)->data())),
        static_cast<const float*>(static_cast<const void*>((*xB)->data())),
        static_cast<const float*>(static_cast<const void*>((*wB)->data())), params);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::copyFloatSliceBatch(const CopyFloatSliceBatchParams& params) noexcept
{
    BufferId dst          = params.dst;
    BufferId src          = params.src;
    std::size_t srcStride = params.srcStride;
    std::size_t srcOffset = params.srcOffset;
    std::size_t sliceLen  = params.sliceLen;
    std::size_t batch     = params.batch;
    if ((sliceLen == 0) || (batch == 0) || (srcOffset + sliceLen > srcStride))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::optional<std::size_t> dBytes = detail::floatBytes(batch * sliceLen);
    const std::optional<std::size_t> sBytes = detail::floatBytes(batch * srcStride);
    if (!dBytes || !sBytes)
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dB   = requireMutable(dst, *dBytes);
    const detail::ConstBufRes sB = requireConst(src, *sBytes);
    if (!dB)
        return std::unexpected(dB.error());
    if (!sB)
        return std::unexpected(sB.error());
    auto* outP       = static_cast<float*>(static_cast<void*>((*dB)->data()));
    const auto* srcP = static_cast<const float*>(static_cast<const void*>((*sB)->data()));
    for (std::size_t t = 0; t < batch; ++t)
        std::memcpy(outP + t * sliceLen, srcP + t * srcStride + srcOffset, sliceLen * sizeof(float));
    return {};
}

std::expected<void, ErrorCode> CpuBackend::flush() noexcept
{
    return {};
}

std::expected<void, ErrorCode> CpuBackend::f32ToF16(BufferId dstF16, BufferId srcF32, std::size_t count) noexcept
{
    if (count == 0)
        return std::unexpected(ErrorCode::InvalidShape);
    const std::optional<std::size_t> dBytes = detail::checkedMul(count, sizeof(std::uint16_t));
    const std::optional<std::size_t> sBytes = detail::floatBytes(count);
    if (!dBytes || !sBytes)
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dB   = requireMutable(dstF16, *dBytes);
    const detail::ConstBufRes sB = requireConst(srcF32, *sBytes);
    if (!dB)
        return std::unexpected(dB.error());
    if (!sB)
        return std::unexpected(sB.error());
    auto* dst       = static_cast<std::uint16_t*>(static_cast<void*>((*dB)->data()));
    const auto* src = static_cast<const float*>(static_cast<const void*>((*sB)->data()));
    for (std::size_t i = 0; i < count; ++i)
        dst[i] = gguf::float32ToFp16(src[i]);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::f16ToF32(BufferId dstF32, BufferId srcF16, std::size_t count) noexcept
{
    if (count == 0)
        return std::unexpected(ErrorCode::InvalidShape);
    const std::optional<std::size_t> dBytes = detail::floatBytes(count);
    const std::optional<std::size_t> sBytes = detail::checkedMul(count, sizeof(std::uint16_t));
    if (!dBytes || !sBytes)
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dB   = requireMutable(dstF32, *dBytes);
    const detail::ConstBufRes sB = requireConst(srcF16, *sBytes);
    if (!dB)
        return std::unexpected(dB.error());
    if (!sB)
        return std::unexpected(sB.error());
    auto* dst       = static_cast<float*>(static_cast<void*>((*dB)->data()));
    const auto* src = static_cast<const std::uint16_t*>(static_cast<const void*>((*sB)->data()));
    for (std::size_t i = 0; i < count; ++i)
        dst[i] = gguf::fp16ToFloat32(src[i]);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::headRmsNormRope(const HeadRmsNormRopeParams& params) noexcept
{
    BufferId dst                            = params.dst;
    BufferId src                            = params.src;
    BufferId weight                         = params.weight;
    std::size_t numHeads                    = params.numHeads;
    std::size_t headDim                     = params.headDim;
    std::size_t posStart                    = params.posStart;
    float freqBase                          = params.freqBase;
    std::size_t ropeDim                     = params.ropeDim;
    std::size_t batch                       = params.batch;
    float eps                               = params.eps;
    const std::expected<void, ErrorCode> ok = headRmsNorm({ dst, src, weight, batch * numHeads, headDim, eps });
    if (!ok) {
        return ok;
    }
    return ropeBatch({ dst, dst, numHeads, headDim, posStart, freqBase, ropeDim, batch });
}

std::expected<void, ErrorCode> CpuBackend::kNormRopeKvStore(const KNormRopeKvStoreParams& params) noexcept
{
    BufferId kCache                        = params.kCache;
    BufferId vCache                        = params.vCache;
    BufferId kIn                           = params.kIn;
    BufferId vIn                           = params.vIn;
    BufferId kNormWeight                   = params.kNormWeight;
    std::size_t numKVHeads                 = params.numKVHeads;
    std::size_t headDim                    = params.headDim;
    std::size_t posStart                   = params.posStart;
    float freqBase                         = params.freqBase;
    std::size_t ropeDim                    = params.ropeDim;
    std::size_t batch                      = params.batch;
    float eps                              = params.eps;
    KvCacheType kvType                     = params.kvType;
    const std::size_t kvDim                = numKVHeads * headDim;
    const std::optional<std::size_t> bytes = detail::floatBytes(batch * kvDim);
    if (!bytes || (numKVHeads == 0) || (headDim == 0) || (batch == 0))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::expected<BufferId, ErrorCode> tmpId = allocate(*bytes);
    if (!tmpId)
        return std::unexpected(tmpId.error());
    std::expected<void, ErrorCode> res
        = headRmsNormRope({ *tmpId, kIn, kNormWeight, numKVHeads, headDim, posStart, freqBase, ropeDim, batch, eps });
    if (res)
        res = kvCacheAppendBatch({ kCache, vCache, *tmpId, vIn, posStart, kvDim, batch, kvType });
    // misra-cpp23-exempt: MISRA-M23-004 (std-expected) - releases temporary Backend buffer via virtual free
    const std::expected<void, ErrorCode> freeRes = free(*tmpId);
    if (!freeRes) {
        if (res) {
            res = freeRes;
        }
    }
    return res;
}

} // namespace compute
