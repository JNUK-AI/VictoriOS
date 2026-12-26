#pragma once

// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / COMP-001, COMP-002, COMP-003, COMP-005.
#include "compute/CpuBackend.hpp"
#include "generic/KernelArgs.hpp"
#include "gguf/Quant.hpp"
#include "gguf/Types.hpp"
#include "x86_64/generic/ThreadPool.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <optional>
#include <span>
#include <vector>

namespace compute {

/// @brief Concrete definition of `CpuBackend::PoolHolder` wrapping `ThreadPool`.
/// @satisfies COMP-001-06
struct CpuBackend::PoolHolder {
    x86_64::generic::ThreadPool pool; ///< Active worker thread pool.

    /// @brief Constructs the wrapped thread pool with `n` threads.
    /// @param[in] n Requested thread count.
    explicit PoolHolder(std::size_t n)
        : pool(n)
    {
    }
};

namespace detail {

/// @brief Result type alias for mutable buffer lookup.
using MutBufRes = std::expected<std::vector<std::byte>*, ErrorCode>;

/// @brief Result type alias for const buffer lookup.
using ConstBufRes = std::expected<const std::vector<std::byte>*, ErrorCode>;

/// @brief Checks whether a floating-point scalar is finite and strictly positive.
/// @param[in] value Scalar value to validate.
/// @return `true` when finite and greater than zero.
/// @throws None (noexcept).
/// @satisfies COMP-001-06
[[nodiscard]] inline bool isValidPositiveFloat(float value) noexcept
{
    return std::isfinite(value) && (value > 0.0F);
}

/// @brief Checks whether any dimension in `dims` is zero.
/// @param[in] dims List of tensor dimensions.
/// @return `true` when at least one dimension is zero.
/// @throws None (noexcept).
/// @satisfies COMP-001-06
[[nodiscard]] inline bool anyZero(std::initializer_list<std::size_t> dims) noexcept
{
    for (const std::size_t d : dims) {
        if (d == 0) {
            return true;
        }
    }
    return false;
}

/// @brief Checks whether all `std::optional` arguments hold values.
/// @tparam Opts Optional types.
/// @param[in] opts Optional values to check.
/// @return `true` when every optional has a value.
/// @throws None (noexcept).
/// @satisfies COMP-001-06
template <typename... Opts> [[nodiscard]] inline bool allPresent(const Opts&... opts) noexcept
{
    return (opts.has_value() && ...);
}

/// @brief Returns the first `ErrorCode` among `std::expected` buffer lookup results.
/// @tparam Results `std::expected` result types.
/// @param[in] results Lookup results in priority order.
/// @return First error code, or `std::nullopt` when all succeeded.
/// @throws None (noexcept).
/// @satisfies COMP-001-06
template <typename... Results>
[[nodiscard]] inline std::optional<ErrorCode> firstError(const Results&... results) noexcept
{
    std::optional<ErrorCode> err;
    const auto check = [&err](const auto& res) noexcept {
        if (!err && !res) {
            err = res.error();
        }
    };
    (check(results), ...);
    return err;
}

/// @brief Overflow-checked multiplication of two `std::size_t` values.
/// @param[in] lhs First factor.
/// @param[in] rhs Second factor.
/// @return Product on success, or `std::nullopt` on overflow.
/// @throws None (noexcept).
/// @satisfies COMP-001-06
[[nodiscard]] inline std::optional<std::size_t> checkedMul(std::size_t lhs, std::size_t rhs) noexcept
{
    if ((lhs != 0) && (rhs > std::numeric_limits<std::size_t>::max() / lhs))
        return std::nullopt;
    return lhs * rhs;
}

/// @brief Overflow-checked byte count for `count` floats.
/// @param[in] count Number of `float` elements.
/// @return Byte count, or `std::nullopt` on overflow.
/// @throws None (noexcept).
/// @satisfies COMP-001-06
[[nodiscard]] inline std::optional<std::size_t> floatBytes(std::size_t count) noexcept
{
    return checkedMul(count, sizeof(float));
}

/// @brief Overflow-checked byte count for `lhs * rhs` floats.
/// @param[in] lhs First dimension.
/// @param[in] rhs Second dimension.
/// @return Byte count, or `std::nullopt` on overflow.
/// @throws None (noexcept).
/// @satisfies COMP-001-06
[[nodiscard]] inline std::optional<std::size_t> floatBytesMul(std::size_t lhs, std::size_t rhs) noexcept
{
    const std::optional<std::size_t> elems = checkedMul(lhs, rhs);
    return elems ? floatBytes(*elems) : std::nullopt;
}

/// @brief Overflow-checked byte count for `a * b * c` floats.
/// @param[in] a First dimension.
/// @param[in] b Second dimension.
/// @param[in] c Third dimension.
/// @return Byte count, or `std::nullopt` on overflow.
/// @throws None (noexcept).
/// @satisfies COMP-001-06
[[nodiscard]] inline std::optional<std::size_t> floatBytesMul3(std::size_t a, std::size_t b, std::size_t c) noexcept
{
    const std::optional<std::size_t> ab = checkedMul(a, b);
    return ab ? floatBytesMul(*ab, c) : std::nullopt;
}

/// @brief Validates whether `headDim` satisfies block alignment for `kvType` (`REQ-009`, `COMP-003`).
/// @param[in] kvType Active KV cache storage format.
/// @param[in] headDim Per-head scalar dimension.
/// @return `true` when every head starts on a valid block boundary.
/// @throws None (noexcept).
/// @satisfies COMP-001-06
[[nodiscard]] inline bool isHeadDimAlignedForKv(KvCacheType kvType, std::size_t headDim) noexcept
{
    if (headDim == 0)
        return false;
    switch (kvType) {
    case KvCacheType::F32:
    case KvCacheType::F16:
        return true;
    case KvCacheType::Q8_0:
    case KvCacheType::Q4_0:
        return (headDim % 32) == 0;
    default:
        return false;
    }
}

/// @brief Encodes one `float32` KV vector row into `dst` according to `kvType` (`REQ-009`, `COMP-003`).
/// @param[out] dst Destination encoded row buffer (size `kvCacheRowBytes(kvType, kvDim)`).
/// @param[in] src Source `float32` pointer (`kvDim` elements).
/// @param[in] kvDim Number of scalar elements in the row.
/// @param[in] kvType Target storage format (`F16`, `Q8_0`, or `Q4_0`).
/// @throws None (noexcept).
/// @satisfies COMP-001-17
inline void encodeKvRow(std::byte* dst, const float* src, std::size_t kvDim, KvCacheType kvType) noexcept
{
    switch (kvType) {
    case KvCacheType::F32:
        std::memcpy(dst, src, kvDim * sizeof(float));
        break;
    // misra-cpp23-exempt: MISRA-M23-026 (std-byteswap-unreachable) - case terminates explicitly
    case KvCacheType::F16:
        for (std::size_t i = 0; i < kvDim; ++i) {
            const std::uint16_t h = gguf::float32ToFp16(src[i]);
            std::memcpy(dst + i * sizeof(std::uint16_t), &h, sizeof(h));
        }
        break;
    // misra-cpp23-exempt: MISRA-M23-026 (std-byteswap-unreachable) - case terminates explicitly
    case KvCacheType::Q8_0:
        for (std::size_t i = 0; i < kvDim; i += 32) {
            gguf::BlockQ80 blk;
            gguf::quantizeQ80(std::span<const float, 32>(src + i, 32), blk);
            std::memcpy(dst + (i / 32) * gguf::q80BlockBytes, &blk, sizeof(blk));
        }
        break;
    // misra-cpp23-exempt: MISRA-M23-026 (std-byteswap-unreachable) - case terminates explicitly
    case KvCacheType::Q4_0:
        for (std::size_t i = 0; i < kvDim; i += 32) {
            gguf::BlockQ40 blk;
            gguf::quantizeQ40(std::span<const float, 32>(src + i, 32), blk);
            std::memcpy(dst + (i / 32) * gguf::q40BlockBytes, &blk, sizeof(blk));
        }
        break;
    default:
        break;
    }
}

/// @brief Decodes one KV head slice from `src` into `dst` floats (`REQ-009`, `COMP-003`).
/// @param[out] dst Output buffer receiving `headDim` decoded floats.
/// @param[in] src Pointer to the start of the encoded head row inside the KV cache.
/// @param[in] headDim Per-head scalar dimension.
/// @param[in] kvType Active KV cache storage format (`F16`, `Q8_0`, or `Q4_0`).
/// @throws None (noexcept).
/// @satisfies COMP-001-17
inline void decodeKvHead(float* dst, const std::byte* src, std::size_t headDim, KvCacheType kvType) noexcept
{
    switch (kvType) {
    case KvCacheType::F32:
        std::memcpy(dst, src, headDim * sizeof(float));
        break;
    // misra-cpp23-exempt: MISRA-M23-026 (std-byteswap-unreachable) - case terminates explicitly
    case KvCacheType::F16:
        for (std::size_t i = 0; i < headDim; ++i) {
            std::uint16_t h = 0;
            std::memcpy(&h, src + i * sizeof(std::uint16_t), sizeof(h));
            dst[i] = gguf::fp16ToFloat32(h);
        }
        break;
    // misra-cpp23-exempt: MISRA-M23-026 (std-byteswap-unreachable) - case terminates explicitly
    case KvCacheType::Q8_0:
        for (std::size_t i = 0; i < headDim; i += 32) {
            gguf::BlockQ80 blk;
            std::memcpy(&blk, src + (i / 32) * gguf::q80BlockBytes, sizeof(blk));
            gguf::dequantizeQ80(blk, std::span<float, 32>(dst + i, 32));
        }
        break;
    // misra-cpp23-exempt: MISRA-M23-026 (std-byteswap-unreachable) - case terminates explicitly
    case KvCacheType::Q4_0:
        for (std::size_t i = 0; i < headDim; i += 32) {
            gguf::BlockQ40 blk;
            std::memcpy(&blk, src + (i / 32) * gguf::q40BlockBytes, sizeof(blk));
            gguf::dequantizeQ40(blk, std::span<float, 32>(dst + i, 32));
        }
        break;
    default:
        break;
    }
}

/// @brief Arguments for single-head quantized GQA attention (`COMP-003`).
/// @satisfies COMP-001-17
struct GqaQuantHeadArgs {
    float* outHead; ///< Output head slice (`headDim` floats).
    const float* qHead; ///< Query head slice (`headDim` floats).
    const std::byte* kCache; ///< Base byte pointer to key cache.
    const std::byte* vCache; ///< Base byte pointer to value cache.
    std::size_t kvHead; ///< KV head index.
    std::size_t headDim; ///< Per-head scalar dimension.
    std::size_t rowBytes; ///< Encoded byte stride between positions.
    std::size_t headBytes; ///< Encoded byte stride of one head.
    std::size_t seqLen; ///< Causal sequence length to attend.
    float scale; ///< Attention dot-product scale.
    KvCacheType kvType; ///< Active KV cache format.
    float* scratch; ///< Scratch buffer (`2 * headDim` floats).
};

/// @brief Online-softmax GQA for one query head against a quantized KV cache (`COMP-003`).
/// @param[in] a Head buffers, strides, and KV format parameters.
/// @throws None (noexcept).
/// @satisfies COMP-001-17
inline void runGqaHeadQuant(const GqaQuantHeadArgs& a) noexcept
{
    float* kBuf = a.scratch;
    float* vBuf = a.scratch + a.headDim;
    for (std::size_t d = 0; d < a.headDim; ++d) {
        a.outHead[d] = 0.0F;
    }
    float runningMax               = -std::numeric_limits<float>::infinity();
    float runningSum               = 0.0F;
    const std::size_t kvHeadOffset = a.kvHead * a.headBytes;
    for (std::size_t t = 0; t < a.seqLen; ++t) {
        const std::size_t off = t * a.rowBytes + kvHeadOffset;
        decodeKvHead(kBuf, a.kCache + off, a.headDim, a.kvType);
        float dot = 0.0F;
        for (std::size_t d = 0; d < a.headDim; ++d) {
            dot += a.qHead[d] * kBuf[d];
        }
        const float score  = dot * a.scale;
        const float newMax = std::max(runningMax, score);
        const float alpha  = std::isinf(runningMax) ? 0.0F : std::exp(runningMax - newMax);
        const float beta   = std::exp(score - newMax);
        runningSum         = runningSum * alpha + beta;
        runningMax         = newMax;
        decodeKvHead(vBuf, a.vCache + off, a.headDim, a.kvType);
        for (std::size_t d = 0; d < a.headDim; ++d) {
            a.outHead[d] = a.outHead[d] * alpha + beta * vBuf[d];
        }
    }
    const float invSum = (runningSum > 0.0F) ? (1.0F / runningSum) : 0.0F;
    for (std::size_t d = 0; d < a.headDim; ++d) {
        a.outHead[d] *= invSum;
    }
}

/// @brief Reads a `float` safely via `std::memcpy` from a byte buffer.
/// @param[in] buf Backing byte vector.
/// @param[in] index Float element index (caller verified bounds).
/// @return Decoded `float`.
/// @throws None (noexcept).
/// @satisfies COMP-001-17
[[nodiscard]] inline float readFloat(const std::vector<std::byte>& buf, std::size_t index) noexcept
{
    float value = 0.0F;
    std::memcpy(&value, buf.data() + index * sizeof(float), sizeof(float));
    return value;
}

/// @brief Writes a `float` safely via `std::memcpy` into a byte buffer.
/// @param[in,out] buf Backing byte vector.
/// @param[in] index Float element index (caller verified bounds).
/// @param[in] value Value to store.
/// @throws None (noexcept).
/// @satisfies COMP-001-17
inline void writeFloat(std::vector<std::byte>& buf, std::size_t index, float value) noexcept
{
    std::memcpy(buf.data() + index * sizeof(float), &value, sizeof(float));
}

/// @brief Writes a `uint32_t` safely via `std::memcpy` into a byte buffer.
/// @param[in,out] buf Backing byte vector.
/// @param[in] index Element index (caller verified bounds).
/// @param[in] value Value to store.
/// @throws None (noexcept).
/// @satisfies COMP-001-17
inline void writeU32(std::vector<std::byte>& buf, std::size_t index, std::uint32_t value) noexcept
{
    std::memcpy(buf.data() + index * sizeof(std::uint32_t), &value, sizeof(std::uint32_t));
}

/// @brief Reads a `uint32_t` safely via `std::memcpy` from a byte buffer.
/// @param[in] buf Backing byte vector.
/// @param[in] index Element index (caller verified bounds).
/// @return Decoded `uint32_t`.
/// @throws None (noexcept).
/// @satisfies COMP-001-17
[[nodiscard]] inline std::uint32_t readU32(const std::vector<std::byte>& buf, std::size_t index) noexcept
{
    std::uint32_t value = 0;
    std::memcpy(&value, buf.data() + index * sizeof(std::uint32_t), sizeof(std::uint32_t));
    return value;
}

/// @brief Block element count and byte size for MoE weight quantization formats.
/// @satisfies COMP-001-17
struct QuantBlockGeom {
    std::size_t elems; ///< Elements per block.
    std::size_t bytes; ///< Encoded bytes per block.
};

/// @brief Returns element count and encoded byte size for a quantised weight type.
[[nodiscard]] std::optional<QuantBlockGeom> quantBlockGeom(gguf::TensorType type) noexcept;
/// @brief Dispatches a single-row Zen 3 dot product when supported.
[[nodiscard]] std::optional<float> dotRowZen3Opt(
    const std::byte* src, gguf::TensorType type, const float* vec, std::size_t cols) noexcept;
/// @brief Scalar floating-point single-row dot product fallback.
[[nodiscard]] float dotRowScalarFloat(
    const std::byte* src, gguf::TensorType type, const float* vec, std::size_t cols) noexcept;
/// @brief Scalar quantised single-row dot product fallback.
[[nodiscard]] float dotRowScalarQuant(
    const std::byte* src, gguf::TensorType type, const float* vec, std::size_t cols) noexcept;
/// @brief Validates GQA head counts, head dimension alignment, and scale.
[[nodiscard]] std::optional<ErrorCode> validateGqaShape(
    std::size_t numQHeads, std::size_t numKVHeads, std::size_t headDim, KvCacheType kvType, float scale) noexcept;
/// @brief Dispatches single-token dense GQA attention to the active CPU tier.
void dispatchDenseGqa(CpuKernelTier tier, x86_64::generic::ThreadPool* pool, const ::generic::GqaArgs& args);

} // namespace detail

} // namespace compute
