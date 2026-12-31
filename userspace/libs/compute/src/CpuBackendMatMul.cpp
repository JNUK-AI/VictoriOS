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

namespace detail {

/// @brief Returns block geometry for sub-4-bit `IQ*` quantization formats.
/// @param[in] type GGUF tensor type.
/// @return Block geometry, or `std::nullopt` when unsupported.
/// @throws None (noexcept).
/// @satisfies COMP-002-04
[[nodiscard]] std::optional<QuantBlockGeom> sub4IqBlockGeom(gguf::TensorType type) noexcept
{
    switch (type) {
    case gguf::TensorType::IQ2_XXS:
        return QuantBlockGeom { gguf::superBlockElements, gguf::iq2XxsBlockBytes };
    case gguf::TensorType::IQ2_XS:
        return QuantBlockGeom { gguf::superBlockElements, gguf::iq2XsBlockBytes };
    case gguf::TensorType::IQ2_S:
        return QuantBlockGeom { gguf::superBlockElements, gguf::iq2SBlockBytes };
    case gguf::TensorType::IQ3_XXS:
        return QuantBlockGeom { gguf::superBlockElements, gguf::iq3XxsBlockBytes };
    case gguf::TensorType::IQ3_S:
        return QuantBlockGeom { gguf::superBlockElements, gguf::iq3SBlockBytes };
    case gguf::TensorType::IQ1_M:
        return QuantBlockGeom { gguf::superBlockElements, gguf::iq1MBlockBytes };
    default:
        return std::nullopt;
    }
}

/// @brief Returns block geometry for supported MoE quantization formats.
/// @param[in] type GGUF tensor type.
/// @return Block geometry, or `std::nullopt` when unsupported.
/// @throws None (noexcept).
/// @satisfies COMP-002-04
[[nodiscard]] std::optional<QuantBlockGeom> quantBlockGeom(gguf::TensorType type) noexcept
{
    switch (type) {
    case gguf::TensorType::F32:
        return QuantBlockGeom { 1, 4 };
    case gguf::TensorType::Q8_0:
        return QuantBlockGeom { gguf::q80BlockElements, gguf::q80BlockBytes };
    case gguf::TensorType::Q2_0:
        return QuantBlockGeom { gguf::q20BlockElements, gguf::q20BlockBytes };
    case gguf::TensorType::IQ4_NL:
        return QuantBlockGeom { gguf::iq4NlBlockElements, gguf::iq4NlBlockBytes };
    case gguf::TensorType::Q4_K:
        return QuantBlockGeom { gguf::superBlockElements, gguf::q4KBlockBytes };
    case gguf::TensorType::Q5_K:
        return QuantBlockGeom { gguf::superBlockElements, gguf::q5KBlockBytes };
    case gguf::TensorType::Q6_K:
        return QuantBlockGeom { gguf::superBlockElements, gguf::q6KBlockBytes };
    case gguf::TensorType::IQ4_XS:
        return QuantBlockGeom { gguf::iq4XsBlockElements, gguf::iq4XsBlockBytes };
    default:
        return sub4IqBlockGeom(type);
    }
}

/// @brief Dispatches fused host row dot product to Zen 3 AVX2 kernels when supported.
/// @param[in] src Encoded weight row pointer.
/// @param[in] type GGUF tensor format.
/// @param[in] vec Input FP32 vector pointer.
/// @param[in] cols Column count.
/// @return Dot product result, or `std::nullopt` to fall back to scalar.
/// @throws None (noexcept).
/// @satisfies COMP-002-04
[[nodiscard]] std::optional<float> dotRowZen3Opt(
    const std::byte* src, gguf::TensorType type, const float* vec, std::size_t cols) noexcept
{
    switch (type) {
    case gguf::TensorType::F32:
        return amd::zen3::dotRowF32(src, vec, cols);
    case gguf::TensorType::Q4_K:
        return amd::zen3::dotRowQ4K(src, vec, cols);
    case gguf::TensorType::Q5_K:
        return amd::zen3::dotRowQ5K(src, vec, cols);
    case gguf::TensorType::Q6_K:
        return amd::zen3::dotRowQ6K(src, vec, cols);
    case gguf::TensorType::Q8_0:
        return amd::zen3::dotRowQ80(src, vec, cols);
    case gguf::TensorType::IQ4_XS:
        return amd::zen3::dotRowIQ4XS(src, vec, cols);
    default:
        return std::nullopt;
    }
}

/// @brief Computes scalar row dot product for unquantized float formats (`F32`, `F16`, `BF16`).
/// @param[in] src Encoded weight row pointer.
/// @param[in] type GGUF tensor format.
/// @param[in] vec Input FP32 vector pointer.
/// @param[in] cols Column count.
/// @return Dot product scalar.
/// @throws None (noexcept).
/// @satisfies COMP-002-04
[[nodiscard]] float dotRowScalarFloat(
    const std::byte* src, gguf::TensorType type, const float* vec, std::size_t cols) noexcept
{
    float acc = 0.0F;
    if (type == gguf::TensorType::F32) {
        for (std::size_t i = 0; i < cols; ++i) {
            float w = 0.0F;
            std::memcpy(&w, src + i * 4, 4);
            acc += w * vec[i];
        }
        return acc;
    }
    for (std::size_t i = 0; i < cols; ++i) {
        std::uint16_t bits = 0;
        std::memcpy(&bits, src + i * 2, 2);
        const float w = (type == gguf::TensorType::F16) ? gguf::fp16ToFloat32(bits) : gguf::bf16ToFloat32(bits);
        acc += w * vec[i];
    }
    return acc;
}

/// @brief Computes scalar row dot product for a block-quantized row format.
/// @tparam BlockT GGUF block struct type.
/// @tparam BlockElems Elements per block.
/// @tparam BlockBytes Encoded bytes per block.
/// @tparam DeqFn Dequantization function type.
/// @param[in] src Encoded weight row pointer.
/// @param[in] vec Input FP32 vector pointer.
/// @param[in] cols Column count.
/// @param[in] deqFn Block dequantization function.
/// @return Dot product scalar.
/// @throws None (noexcept).
/// @satisfies COMP-002-04
template <typename BlockT, std::size_t BlockElems, std::size_t BlockBytes, typename DeqFn>
[[nodiscard]] float dotRowBlockScalar(const std::byte* src, const float* vec, std::size_t cols, DeqFn deqFn) noexcept
{
    float acc                = 0.0F;
    const std::size_t blocks = cols / BlockElems;
    float tmp[BlockElems] {};
    for (std::size_t b = 0; b < blocks; ++b) {
        BlockT blk {};
        std::memcpy(&blk, src + b * BlockBytes, sizeof(blk));
        deqFn(blk, std::span<float, BlockElems>(tmp, BlockElems));
        for (std::size_t i = 0; i < BlockElems; ++i) {
            acc += tmp[i] * vec[b * BlockElems + i];
        }
    }
    return acc;
}

/// @brief Dispatches scalar sub-4-bit `IQ*` row dot products (`GGUF v3`, `COMP-002-04`).
/// @param[in] src Encoded weight row pointer.
/// @param[in] type GGUF tensor format.
/// @param[in] vec Input FP32 vector pointer.
/// @param[in] cols Column count.
/// @return Dot product scalar (`0.0F` when unsupported).
/// @throws None (noexcept).
/// @satisfies COMP-002-04
[[nodiscard]] float dotRowSub4IqQuant(
    const std::byte* src, gguf::TensorType type, const float* vec, std::size_t cols) noexcept
{
    switch (type) {
    case gguf::TensorType::IQ2_XXS:
        return dotRowBlockScalar<gguf::BlockIQ2XXS, gguf::superBlockElements, gguf::iq2XxsBlockBytes>(
            src, vec, cols, &gguf::dequantizeIQ2XXS);
    case gguf::TensorType::IQ2_XS:
        return dotRowBlockScalar<gguf::BlockIQ2XS, gguf::superBlockElements, gguf::iq2XsBlockBytes>(
            src, vec, cols, &gguf::dequantizeIQ2XS);
    case gguf::TensorType::IQ2_S:
        return dotRowBlockScalar<gguf::BlockIQ2S, gguf::superBlockElements, gguf::iq2SBlockBytes>(
            src, vec, cols, &gguf::dequantizeIQ2S);
    case gguf::TensorType::IQ3_XXS:
        return dotRowBlockScalar<gguf::BlockIQ3XXS, gguf::superBlockElements, gguf::iq3XxsBlockBytes>(
            src, vec, cols, &gguf::dequantizeIQ3XXS);
    case gguf::TensorType::IQ3_S:
        return dotRowBlockScalar<gguf::BlockIQ3S, gguf::superBlockElements, gguf::iq3SBlockBytes>(
            src, vec, cols, &gguf::dequantizeIQ3S);
    case gguf::TensorType::IQ1_M:
        return dotRowBlockScalar<gguf::BlockIQ1M, gguf::superBlockElements, gguf::iq1MBlockBytes>(
            src, vec, cols, &gguf::dequantizeIQ1M);
    default:
        return 0.0F;
    }
}

/// @brief Dispatches scalar block-quantized row dot product for supported GGUF formats.
/// @param[in] src Encoded weight row pointer.
/// @param[in] type GGUF tensor format.
/// @param[in] vec Input FP32 vector pointer.
/// @param[in] cols Column count.
/// @return Dot product scalar (`0.0F` when unsupported).
/// @throws None (noexcept).
/// @satisfies COMP-002-04
[[nodiscard]] float dotRowScalarQuant(
    const std::byte* src, gguf::TensorType type, const float* vec, std::size_t cols) noexcept
{
    switch (type) {
    case gguf::TensorType::Q8_0:
        return dotRowBlockScalar<gguf::BlockQ80, gguf::q80BlockElements, gguf::q80BlockBytes>(
            src, vec, cols, &gguf::dequantizeQ80);
    case gguf::TensorType::Q2_0:
        return dotRowBlockScalar<gguf::BlockQ20, gguf::q20BlockElements, gguf::q20BlockBytes>(
            src, vec, cols, &gguf::dequantizeQ20);
    case gguf::TensorType::IQ4_NL:
        return dotRowBlockScalar<gguf::BlockIQ4NL, gguf::iq4NlBlockElements, gguf::iq4NlBlockBytes>(
            src, vec, cols, &gguf::dequantizeIQ4NL);
    case gguf::TensorType::IQ4_XS:
        return dotRowBlockScalar<gguf::BlockIQ4XS, gguf::iq4XsBlockElements, gguf::iq4XsBlockBytes>(
            src, vec, cols, &gguf::dequantizeIQ4XS);
    case gguf::TensorType::Q4_K:
        return dotRowBlockScalar<gguf::BlockQ4K, gguf::superBlockElements, gguf::q4KBlockBytes>(
            src, vec, cols, &gguf::dequantizeQ4K);
    case gguf::TensorType::Q5_K:
        return dotRowBlockScalar<gguf::BlockQ5K, gguf::superBlockElements, gguf::q5KBlockBytes>(
            src, vec, cols, &gguf::dequantizeQ5K);
    case gguf::TensorType::Q6_K:
        return dotRowBlockScalar<gguf::BlockQ6K, gguf::superBlockElements, gguf::q6KBlockBytes>(
            src, vec, cols, &gguf::dequantizeQ6K);
    default:
        return dotRowSub4IqQuant(src, type, vec, cols);
    }
}

} // namespace detail

std::expected<void, ErrorCode> CpuBackend::matVecF32(
    BufferId dst, BufferId weights, BufferId vec, std::size_t rows, std::size_t cols) noexcept
{
    if (detail::anyZero({ rows, cols }))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::optional<std::size_t> matElems = detail::checkedMul(rows, cols);
    if (!matElems)
        return std::unexpected(ErrorCode::InvalidSize);
    const std::optional<std::size_t> wBytes = detail::floatBytes(*matElems);
    const std::optional<std::size_t> vBytes = detail::floatBytes(cols);
    const std::optional<std::size_t> dBytes = detail::floatBytes(rows);
    if (!detail::allPresent(wBytes, vBytes, dBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dBuf       = requireMutable(dst, *dBytes);
    const detail::ConstBufRes wBuf     = requireConst(weights, *wBytes);
    const detail::ConstBufRes vBuf     = requireConst(vec, *vBytes);
    const std::optional<ErrorCode> err = detail::firstError(dBuf, wBuf, vBuf);
    if (err) {
        return std::unexpected(*err);
    }
    switch (m_tier) {
    case CpuKernelTier::AmdZen3:
        amd::zen3::matVecF32(m_pool->pool, { **dBuf, **wBuf, **vBuf, rows, cols });
        break;
    case CpuKernelTier::X8664Generic:
        x86_64::generic::matVecF32(m_pool->pool, { **dBuf, **wBuf, **vBuf, rows, cols });
        break;
    case CpuKernelTier::Generic:
        generic::matVecF32(**dBuf, **wBuf, **vBuf, rows, cols);
        break;
    default:
        break;
    }
    return {};
}

std::expected<void, ErrorCode> CpuBackend::matVecQ4K(
    BufferId dst, BufferId q4kWeights, BufferId vec, std::size_t rows, std::size_t cols) noexcept
{
    if (detail::anyZero({ rows, cols }) || ((cols % gguf::superBlockElements) != 0))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::size_t blocksPerRow               = cols / gguf::superBlockElements;
    const std::optional<std::size_t> totalBlocks = detail::checkedMul(rows, blocksPerRow);
    if (!totalBlocks)
        return std::unexpected(ErrorCode::InvalidSize);
    const std::optional<std::size_t> wBytes = detail::checkedMul(*totalBlocks, gguf::q4KBlockBytes);
    const std::optional<std::size_t> vBytes = detail::floatBytes(cols);
    const std::optional<std::size_t> dBytes = detail::floatBytes(rows);
    if (!detail::allPresent(wBytes, vBytes, dBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dBuf       = requireMutable(dst, *dBytes);
    const detail::ConstBufRes wBuf     = requireConst(q4kWeights, *wBytes);
    const detail::ConstBufRes vBuf     = requireConst(vec, *vBytes);
    const std::optional<ErrorCode> err = detail::firstError(dBuf, wBuf, vBuf);
    if (err) {
        return std::unexpected(*err);
    }
    switch (m_tier) {
    case CpuKernelTier::AmdZen3:
        amd::zen3::matVecQ4K(m_pool->pool, { **dBuf, **wBuf, **vBuf, rows, cols });
        break;
    case CpuKernelTier::X8664Generic:
        x86_64::generic::matVecQ4K(m_pool->pool, { **dBuf, **wBuf, **vBuf, rows, cols });
        break;
    case CpuKernelTier::Generic:
        generic::matVecQ4K(**dBuf, **wBuf, **vBuf, rows, cols);
        break;
    default:
        break;
    }
    return {};
}

std::expected<void, ErrorCode> CpuBackend::matVecQ5K(
    BufferId dst, BufferId q5kWeights, BufferId vec, std::size_t rows, std::size_t cols) noexcept
{
    if (detail::anyZero({ rows, cols }) || ((cols % gguf::superBlockElements) != 0))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::size_t blocksPerRow               = cols / gguf::superBlockElements;
    const std::optional<std::size_t> totalBlocks = detail::checkedMul(rows, blocksPerRow);
    if (!totalBlocks)
        return std::unexpected(ErrorCode::InvalidSize);
    const std::optional<std::size_t> wBytes = detail::checkedMul(*totalBlocks, gguf::q5KBlockBytes);
    const std::optional<std::size_t> vBytes = detail::floatBytes(cols);
    const std::optional<std::size_t> dBytes = detail::floatBytes(rows);
    if (!detail::allPresent(wBytes, vBytes, dBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dBuf       = requireMutable(dst, *dBytes);
    const detail::ConstBufRes wBuf     = requireConst(q5kWeights, *wBytes);
    const detail::ConstBufRes vBuf     = requireConst(vec, *vBytes);
    const std::optional<ErrorCode> err = detail::firstError(dBuf, wBuf, vBuf);
    if (err) {
        return std::unexpected(*err);
    }
    switch (m_tier) {
    case CpuKernelTier::AmdZen3:
        amd::zen3::matVecQ5K(m_pool->pool, { **dBuf, **wBuf, **vBuf, rows, cols });
        break;
    case CpuKernelTier::X8664Generic:
        x86_64::generic::matVecQ5K(m_pool->pool, { **dBuf, **wBuf, **vBuf, rows, cols });
        break;
    case CpuKernelTier::Generic:
        generic::matVecQ5K(**dBuf, **wBuf, **vBuf, rows, cols);
        break;
    default:
        break;
    }
    return {};
}

std::expected<void, ErrorCode> CpuBackend::matVecQ6K(
    BufferId dst, BufferId q6kWeights, BufferId vec, std::size_t rows, std::size_t cols) noexcept
{
    if (detail::anyZero({ rows, cols }) || ((cols % gguf::superBlockElements) != 0))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::size_t blocksPerRow               = cols / gguf::superBlockElements;
    const std::optional<std::size_t> totalBlocks = detail::checkedMul(rows, blocksPerRow);
    if (!totalBlocks)
        return std::unexpected(ErrorCode::InvalidSize);
    const std::optional<std::size_t> wBytes = detail::checkedMul(*totalBlocks, gguf::q6KBlockBytes);
    const std::optional<std::size_t> vBytes = detail::floatBytes(cols);
    const std::optional<std::size_t> dBytes = detail::floatBytes(rows);
    if (!detail::allPresent(wBytes, vBytes, dBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dBuf       = requireMutable(dst, *dBytes);
    const detail::ConstBufRes wBuf     = requireConst(q6kWeights, *wBytes);
    const detail::ConstBufRes vBuf     = requireConst(vec, *vBytes);
    const std::optional<ErrorCode> err = detail::firstError(dBuf, wBuf, vBuf);
    if (err) {
        return std::unexpected(*err);
    }
    switch (m_tier) {
    case CpuKernelTier::AmdZen3:
        amd::zen3::matVecQ6K(m_pool->pool, { **dBuf, **wBuf, **vBuf, rows, cols });
        break;
    case CpuKernelTier::X8664Generic:
        x86_64::generic::matVecQ6K(m_pool->pool, { **dBuf, **wBuf, **vBuf, rows, cols });
        break;
    case CpuKernelTier::Generic:
        generic::matVecQ6K(**dBuf, **wBuf, **vBuf, rows, cols);
        break;
    default:
        break;
    }
    return {};
}

std::expected<void, ErrorCode> CpuBackend::fusedSwiGluQ4K(const FusedSwiGluParams& params) noexcept
{
    BufferId dst         = params.dst;
    BufferId gateWeights = params.gateWeights;
    BufferId upWeights   = params.upWeights;
    BufferId vec         = params.vec;
    std::size_t rows     = params.rows;
    std::size_t cols     = params.cols;
    if (detail::anyZero({ rows, cols }) || ((cols % gguf::superBlockElements) != 0))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::size_t blocksPerRow               = cols / gguf::superBlockElements;
    const std::optional<std::size_t> totalBlocks = detail::checkedMul(rows, blocksPerRow);
    if (!totalBlocks)
        return std::unexpected(ErrorCode::InvalidSize);
    const std::optional<std::size_t> wBytes = detail::checkedMul(*totalBlocks, gguf::q4KBlockBytes);
    const std::optional<std::size_t> vBytes = detail::floatBytes(cols);
    const std::optional<std::size_t> dBytes = detail::floatBytes(rows);
    if (!detail::allPresent(wBytes, vBytes, dBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dBuf       = requireMutable(dst, *dBytes);
    const detail::ConstBufRes gBuf     = requireConst(gateWeights, *wBytes);
    const detail::ConstBufRes uBuf     = requireConst(upWeights, *wBytes);
    const detail::ConstBufRes vBuf     = requireConst(vec, *vBytes);
    const std::optional<ErrorCode> err = detail::firstError(dBuf, gBuf, uBuf, vBuf);
    if (err) {
        return std::unexpected(*err);
    }
    switch (m_tier) {
    case CpuKernelTier::AmdZen3:
        amd::zen3::fusedSwiGluQ4K(m_pool->pool, { **dBuf, **gBuf, **uBuf, **vBuf, rows, cols });
        break;
    case CpuKernelTier::X8664Generic:
        x86_64::generic::fusedSwiGluQ4K(m_pool->pool, { **dBuf, **gBuf, **uBuf, **vBuf, rows, cols });
        break;
    case CpuKernelTier::Generic:
        generic::fusedSwiGluQ4K({ **dBuf, **gBuf, **uBuf, **vBuf, rows, cols });
        break;
    default:
        break;
    }
    return {};
}

std::expected<void, ErrorCode> CpuBackend::fusedSwiGluQ5K(const FusedSwiGluParams& params) noexcept
{
    BufferId dst         = params.dst;
    BufferId gateWeights = params.gateWeights;
    BufferId upWeights   = params.upWeights;
    BufferId vec         = params.vec;
    std::size_t rows     = params.rows;
    std::size_t cols     = params.cols;
    if (detail::anyZero({ rows, cols }) || ((cols % 256) != 0))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::size_t bpr                   = cols / 256;
    const std::optional<std::size_t> wBytes = detail::checkedMul(rows, bpr * 176);
    const std::optional<std::size_t> dBytes = detail::floatBytes(rows);
    const std::optional<std::size_t> vBytes = detail::floatBytes(cols);
    if (!detail::allPresent(wBytes, dBytes, vBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dBuf   = requireMutable(dst, *dBytes);
    const detail::ConstBufRes gBuf = requireConst(gateWeights, *wBytes);
    const detail::ConstBufRes uBuf = requireConst(upWeights, *wBytes);
    const detail::ConstBufRes vBuf = requireConst(vec, *vBytes);
    if (!detail::allPresent(dBuf, gBuf, uBuf, vBuf))
        return std::unexpected(ErrorCode::InvalidBuffer);
    auto* outP                 = static_cast<float*>(static_cast<void*>((*dBuf)->data()));
    const std::byte* gP        = (*gBuf)->data();
    const std::byte* uP        = (*uBuf)->data();
    const auto* vP             = static_cast<const float*>(static_cast<const void*>((*vBuf)->data()));
    const std::size_t rowBytes = bpr * 176;
    for (std::size_t r = 0; r < rows; ++r) {
        const float g = dotQuantizedRow(gP + r * rowBytes, gguf::TensorType::Q5_K, vP, cols);
        const float u = dotQuantizedRow(uP + r * rowBytes, gguf::TensorType::Q5_K, vP, cols);
        outP[r]       = (g / (1.0F + std::exp(-g))) * u;
    }
    return {};
}

std::expected<void, ErrorCode> CpuBackend::fusedSwiGluQ6K(const FusedSwiGluParams& params) noexcept
{
    BufferId dst         = params.dst;
    BufferId gateWeights = params.gateWeights;
    BufferId upWeights   = params.upWeights;
    BufferId vec         = params.vec;
    std::size_t rows     = params.rows;
    std::size_t cols     = params.cols;
    if (detail::anyZero({ rows, cols }) || ((cols % 256) != 0))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::size_t bpr                   = cols / 256;
    const std::optional<std::size_t> wBytes = detail::checkedMul(rows, bpr * 210);
    const std::optional<std::size_t> dBytes = detail::floatBytes(rows);
    const std::optional<std::size_t> vBytes = detail::floatBytes(cols);
    if (!detail::allPresent(wBytes, dBytes, vBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dBuf   = requireMutable(dst, *dBytes);
    const detail::ConstBufRes gBuf = requireConst(gateWeights, *wBytes);
    const detail::ConstBufRes uBuf = requireConst(upWeights, *wBytes);
    const detail::ConstBufRes vBuf = requireConst(vec, *vBytes);
    if (!detail::allPresent(dBuf, gBuf, uBuf, vBuf))
        return std::unexpected(ErrorCode::InvalidBuffer);
    auto* outP                 = static_cast<float*>(static_cast<void*>((*dBuf)->data()));
    const std::byte* gP        = (*gBuf)->data();
    const std::byte* uP        = (*uBuf)->data();
    const auto* vP             = static_cast<const float*>(static_cast<const void*>((*vBuf)->data()));
    const std::size_t rowBytes = bpr * 210;
    for (std::size_t r = 0; r < rows; ++r) {
        const float g = dotQuantizedRow(gP + r * rowBytes, gguf::TensorType::Q6_K, vP, cols);
        const float u = dotQuantizedRow(uP + r * rowBytes, gguf::TensorType::Q6_K, vP, cols);
        outP[r]       = (g / (1.0F + std::exp(-g))) * u;
    }
    return {};
}

std::expected<void, ErrorCode> CpuBackend::fusedSwiGluQ80(const FusedSwiGluParams& params) noexcept
{
    BufferId dst         = params.dst;
    BufferId gateWeights = params.gateWeights;
    BufferId upWeights   = params.upWeights;
    BufferId vec         = params.vec;
    std::size_t rows     = params.rows;
    std::size_t cols     = params.cols;
    if (detail::anyZero({ rows, cols }) || ((cols % gguf::q80BlockElements) != 0))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::size_t bpr                   = cols / gguf::q80BlockElements;
    const std::optional<std::size_t> wBytes = detail::checkedMul(rows, bpr * gguf::q80BlockBytes);
    const std::optional<std::size_t> dBytes = detail::floatBytes(rows);
    const std::optional<std::size_t> vBytes = detail::floatBytes(cols);
    if (!detail::allPresent(wBytes, dBytes, vBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dBuf   = requireMutable(dst, *dBytes);
    const detail::ConstBufRes gBuf = requireConst(gateWeights, *wBytes);
    const detail::ConstBufRes uBuf = requireConst(upWeights, *wBytes);
    const detail::ConstBufRes vBuf = requireConst(vec, *vBytes);
    if (!detail::allPresent(dBuf, gBuf, uBuf, vBuf))
        return std::unexpected(ErrorCode::InvalidBuffer);
    auto* outP                 = static_cast<float*>(static_cast<void*>((*dBuf)->data()));
    const std::byte* gP        = (*gBuf)->data();
    const std::byte* uP        = (*uBuf)->data();
    const auto* vP             = static_cast<const float*>(static_cast<const void*>((*vBuf)->data()));
    const std::size_t rowBytes = bpr * gguf::q80BlockBytes;
    for (std::size_t r = 0; r < rows; ++r) {
        const float g = dotQuantizedRow(gP + r * rowBytes, gguf::TensorType::Q8_0, vP, cols);
        const float u = dotQuantizedRow(uP + r * rowBytes, gguf::TensorType::Q8_0, vP, cols);
        outP[r]       = (g / (1.0F + std::exp(-g))) * u;
    }
    return {};
}

std::expected<void, ErrorCode> CpuBackend::embeddingLookupF32(
    BufferId dst, BufferId weights, std::size_t tokenId, std::size_t vocabSize, std::size_t cols) noexcept
{
    if (detail::anyZero({ cols, vocabSize }))
        return std::unexpected(ErrorCode::InvalidShape);
    if (tokenId >= vocabSize)
        return std::unexpected(ErrorCode::OutOfBounds);
    const std::optional<std::size_t> rowBytes = detail::floatBytes(cols);
    const std::optional<std::size_t> srcBytes = rowBytes ? detail::checkedMul(vocabSize, *rowBytes) : std::nullopt;
    if (!rowBytes || !srcBytes)
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dBuf   = requireMutable(dst, *rowBytes);
    const detail::ConstBufRes eBuf = requireConst(weights, *srcBytes);
    if (!dBuf)
        return std::unexpected(dBuf.error());
    if (!eBuf)
        return std::unexpected(eBuf.error());
    generic::embeddingLookupF32(**dBuf, **eBuf, tokenId, cols);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::embeddingLookupQ4K(
    BufferId dst, BufferId q4kWeights, std::size_t tokenId, std::size_t vocabSize, std::size_t cols) noexcept
{
    if (detail::anyZero({ cols, vocabSize }) || ((cols % gguf::superBlockElements) != 0))
        return std::unexpected(ErrorCode::InvalidShape);
    if (tokenId >= vocabSize)
        return std::unexpected(ErrorCode::OutOfBounds);
    const std::size_t blocksPerRow            = cols / gguf::superBlockElements;
    const std::optional<std::size_t> rowBytes = detail::checkedMul(blocksPerRow, gguf::q4KBlockBytes);
    const std::optional<std::size_t> srcBytes = rowBytes ? detail::checkedMul(vocabSize, *rowBytes) : std::nullopt;
    const std::optional<std::size_t> dBytes   = detail::floatBytes(cols);
    if (!detail::allPresent(rowBytes, srcBytes, dBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dBuf   = requireMutable(dst, *dBytes);
    const detail::ConstBufRes eBuf = requireConst(q4kWeights, *srcBytes);
    if (!dBuf)
        return std::unexpected(dBuf.error());
    if (!eBuf)
        return std::unexpected(eBuf.error());
    generic::embeddingLookupQ4K(**dBuf, **eBuf, tokenId, cols);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::embeddingLookupQ5K(
    BufferId dst, BufferId q5kWeights, std::size_t tokenId, std::size_t vocabSize, std::size_t cols) noexcept
{
    if (detail::anyZero({ cols, vocabSize }) || ((cols % gguf::superBlockElements) != 0))
        return std::unexpected(ErrorCode::InvalidShape);
    if (tokenId >= vocabSize)
        return std::unexpected(ErrorCode::OutOfBounds);
    const std::size_t blocksPerRow            = cols / gguf::superBlockElements;
    const std::optional<std::size_t> rowBytes = detail::checkedMul(blocksPerRow, gguf::q5KBlockBytes);
    const std::optional<std::size_t> srcBytes = rowBytes ? detail::checkedMul(vocabSize, *rowBytes) : std::nullopt;
    const std::optional<std::size_t> dBytes   = detail::floatBytes(cols);
    if (!detail::allPresent(rowBytes, srcBytes, dBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dBuf   = requireMutable(dst, *dBytes);
    const detail::ConstBufRes eBuf = requireConst(q5kWeights, *srcBytes);
    if (!dBuf)
        return std::unexpected(dBuf.error());
    if (!eBuf)
        return std::unexpected(eBuf.error());
    generic::embeddingLookupQ5K(**dBuf, **eBuf, tokenId, cols);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::embeddingLookupQ6K(
    BufferId dst, BufferId q6kWeights, std::size_t tokenId, std::size_t vocabSize, std::size_t cols) noexcept
{
    if (detail::anyZero({ cols, vocabSize }) || ((cols % gguf::superBlockElements) != 0))
        return std::unexpected(ErrorCode::InvalidShape);
    if (tokenId >= vocabSize)
        return std::unexpected(ErrorCode::OutOfBounds);
    const std::size_t blocksPerRow            = cols / gguf::superBlockElements;
    const std::optional<std::size_t> rowBytes = detail::checkedMul(blocksPerRow, gguf::q6KBlockBytes);
    const std::optional<std::size_t> srcBytes = rowBytes ? detail::checkedMul(vocabSize, *rowBytes) : std::nullopt;
    const std::optional<std::size_t> dBytes   = detail::floatBytes(cols);
    if (!detail::allPresent(rowBytes, srcBytes, dBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dBuf   = requireMutable(dst, *dBytes);
    const detail::ConstBufRes eBuf = requireConst(q6kWeights, *srcBytes);
    if (!dBuf)
        return std::unexpected(dBuf.error());
    if (!eBuf)
        return std::unexpected(eBuf.error());
    generic::embeddingLookupQ6K(**dBuf, **eBuf, tokenId, cols);
    return {};
}

std::expected<void, ErrorCode> CpuBackend::matMatF32(const MatMatParams& params) noexcept
{
    BufferId dst      = params.dst;
    BufferId weights  = params.weights;
    BufferId x        = params.mat;
    std::size_t rows  = params.rows;
    std::size_t cols  = params.cols;
    std::size_t batch = params.batch;
    if (detail::anyZero({ rows, cols, batch }))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::optional<std::size_t> wElems = detail::checkedMul(rows, cols);
    const std::optional<std::size_t> xElems = detail::checkedMul(batch, cols);
    const std::optional<std::size_t> dElems = detail::checkedMul(batch, rows);
    if (!detail::allPresent(wElems, xElems, dElems))
        return std::unexpected(ErrorCode::InvalidSize);
    const std::optional<std::size_t> wBytes = detail::floatBytes(*wElems);
    const std::optional<std::size_t> xBytes = detail::floatBytes(*xElems);
    const std::optional<std::size_t> dBytes = detail::floatBytes(*dElems);
    if (!detail::allPresent(wBytes, xBytes, dBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dBuf       = requireMutable(dst, *dBytes);
    const detail::ConstBufRes wBuf     = requireConst(weights, *wBytes);
    const detail::ConstBufRes xBuf     = requireConst(x, *xBytes);
    const std::optional<ErrorCode> err = detail::firstError(dBuf, wBuf, xBuf);
    if (err) {
        return std::unexpected(*err);
    }
    switch (m_tier) {
    case CpuKernelTier::AmdZen3:
        amd::zen3::matMatF32(m_pool->pool, { **dBuf, **wBuf, **xBuf, rows, cols, batch });
        break;
    case CpuKernelTier::X8664Generic:
        x86_64::generic::matMatF32(m_pool->pool, { **dBuf, **wBuf, **xBuf, rows, cols, batch });
        break;
    case CpuKernelTier::Generic:
        generic::matMatF32({ **dBuf, **wBuf, **xBuf, rows, cols, batch });
        break;
    default:
        break;
    }
    return {};
}

std::expected<void, ErrorCode> CpuBackend::matMatQ4K(const MatMatParams& params) noexcept
{
    BufferId dst        = params.dst;
    BufferId q4kWeights = params.weights;
    BufferId x          = params.mat;
    std::size_t rows    = params.rows;
    std::size_t cols    = params.cols;
    std::size_t batch   = params.batch;
    if (detail::anyZero({ rows, cols, batch }) || ((cols % gguf::superBlockElements) != 0))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::size_t blocksPerRow               = cols / gguf::superBlockElements;
    const std::optional<std::size_t> totalBlocks = detail::checkedMul(rows, blocksPerRow);
    const std::optional<std::size_t> xElems      = detail::checkedMul(batch, cols);
    const std::optional<std::size_t> dElems      = detail::checkedMul(batch, rows);
    if (!detail::allPresent(totalBlocks, xElems, dElems))
        return std::unexpected(ErrorCode::InvalidSize);
    const std::optional<std::size_t> wBytes = detail::checkedMul(*totalBlocks, gguf::q4KBlockBytes);
    const std::optional<std::size_t> xBytes = detail::floatBytes(*xElems);
    const std::optional<std::size_t> dBytes = detail::floatBytes(*dElems);
    if (!detail::allPresent(wBytes, xBytes, dBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dBuf       = requireMutable(dst, *dBytes);
    const detail::ConstBufRes wBuf     = requireConst(q4kWeights, *wBytes);
    const detail::ConstBufRes xBuf     = requireConst(x, *xBytes);
    const std::optional<ErrorCode> err = detail::firstError(dBuf, wBuf, xBuf);
    if (err) {
        return std::unexpected(*err);
    }
    switch (m_tier) {
    case CpuKernelTier::AmdZen3:
        amd::zen3::matMatQ4K(m_pool->pool, { **dBuf, **wBuf, **xBuf, rows, cols, batch });
        break;
    case CpuKernelTier::X8664Generic:
        x86_64::generic::matMatQ4K(m_pool->pool, { **dBuf, **wBuf, **xBuf, rows, cols, batch });
        break;
    case CpuKernelTier::Generic:
        generic::matMatQ4K({ **dBuf, **wBuf, **xBuf, rows, cols, batch });
        break;
    default:
        break;
    }
    return {};
}

std::expected<void, ErrorCode> CpuBackend::matMatQ5K(const MatMatParams& params) noexcept
{
    BufferId dst        = params.dst;
    BufferId q5kWeights = params.weights;
    BufferId x          = params.mat;
    std::size_t rows    = params.rows;
    std::size_t cols    = params.cols;
    std::size_t batch   = params.batch;
    if (detail::anyZero({ rows, cols, batch }) || ((cols % gguf::superBlockElements) != 0))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::size_t blocksPerRow               = cols / gguf::superBlockElements;
    const std::optional<std::size_t> totalBlocks = detail::checkedMul(rows, blocksPerRow);
    const std::optional<std::size_t> xElems      = detail::checkedMul(batch, cols);
    const std::optional<std::size_t> dElems      = detail::checkedMul(batch, rows);
    if (!detail::allPresent(totalBlocks, xElems, dElems))
        return std::unexpected(ErrorCode::InvalidSize);
    const std::optional<std::size_t> wBytes = detail::checkedMul(*totalBlocks, gguf::q5KBlockBytes);
    const std::optional<std::size_t> xBytes = detail::floatBytes(*xElems);
    const std::optional<std::size_t> dBytes = detail::floatBytes(*dElems);
    if (!detail::allPresent(wBytes, xBytes, dBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dBuf       = requireMutable(dst, *dBytes);
    const detail::ConstBufRes wBuf     = requireConst(q5kWeights, *wBytes);
    const detail::ConstBufRes xBuf     = requireConst(x, *xBytes);
    const std::optional<ErrorCode> err = detail::firstError(dBuf, wBuf, xBuf);
    if (err) {
        return std::unexpected(*err);
    }
    switch (m_tier) {
    case CpuKernelTier::AmdZen3:
        amd::zen3::matMatQ5K(m_pool->pool, { **dBuf, **wBuf, **xBuf, rows, cols, batch });
        break;
    case CpuKernelTier::X8664Generic:
        x86_64::generic::matMatQ5K(m_pool->pool, { **dBuf, **wBuf, **xBuf, rows, cols, batch });
        break;
    case CpuKernelTier::Generic:
        generic::matMatQ5K({ **dBuf, **wBuf, **xBuf, rows, cols, batch });
        break;
    default:
        break;
    }
    return {};
}

std::expected<void, ErrorCode> CpuBackend::matMatQ6K(const MatMatParams& params) noexcept
{
    BufferId dst        = params.dst;
    BufferId q6kWeights = params.weights;
    BufferId x          = params.mat;
    std::size_t rows    = params.rows;
    std::size_t cols    = params.cols;
    std::size_t batch   = params.batch;
    if (detail::anyZero({ rows, cols, batch }) || ((cols % gguf::superBlockElements) != 0))
        return std::unexpected(ErrorCode::InvalidShape);
    const std::size_t blocksPerRow               = cols / gguf::superBlockElements;
    const std::optional<std::size_t> totalBlocks = detail::checkedMul(rows, blocksPerRow);
    const std::optional<std::size_t> xElems      = detail::checkedMul(batch, cols);
    const std::optional<std::size_t> dElems      = detail::checkedMul(batch, rows);
    if (!detail::allPresent(totalBlocks, xElems, dElems))
        return std::unexpected(ErrorCode::InvalidSize);
    const std::optional<std::size_t> wBytes = detail::checkedMul(*totalBlocks, gguf::q6KBlockBytes);
    const std::optional<std::size_t> xBytes = detail::floatBytes(*xElems);
    const std::optional<std::size_t> dBytes = detail::floatBytes(*dElems);
    if (!detail::allPresent(wBytes, xBytes, dBytes))
        return std::unexpected(ErrorCode::InvalidSize);
    const detail::MutBufRes dBuf       = requireMutable(dst, *dBytes);
    const detail::ConstBufRes wBuf     = requireConst(q6kWeights, *wBytes);
    const detail::ConstBufRes xBuf     = requireConst(x, *xBytes);
    const std::optional<ErrorCode> err = detail::firstError(dBuf, wBuf, xBuf);
    if (err) {
        return std::unexpected(*err);
    }
    switch (m_tier) {
    case CpuKernelTier::AmdZen3:
        amd::zen3::matMatQ6K(m_pool->pool, { **dBuf, **wBuf, **xBuf, rows, cols, batch });
        break;
    case CpuKernelTier::X8664Generic:
        x86_64::generic::matMatQ6K(m_pool->pool, { **dBuf, **wBuf, **xBuf, rows, cols, batch });
        break;
    case CpuKernelTier::Generic:
        generic::matMatQ6K({ **dBuf, **wBuf, **xBuf, rows, cols, batch });
        break;
    default:
        break;
    }
    return {};
}

} // namespace compute
