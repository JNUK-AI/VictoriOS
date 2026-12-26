#pragma once

// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / COMP-002, COMP-003, COMP-005.
#include "generic/KernelArgs.hpp"
#include <cstddef>
#include <cstdint>
#include <vector>

/// @brief Portable ISO C++23 scalar reference kernels (`generic/`).
namespace generic {

/// @brief Elementwise addition `dst[i] = a[i] + b[i]` (`COMP-003`, `COMP-005`).
/// @param dst Output float byte buffer.
/// @param a First input float byte buffer.
/// @param b Second input float byte buffer.
/// @param count Number of float elements.
/// @throws None (noexcept).
void add(std::vector<std::byte>& dst, const std::vector<std::byte>& a, const std::vector<std::byte>& b,
    std::size_t count) noexcept;

/// @brief Weighted RMS normalisation over a single vector (`COMP-003`, `COMP-005`).
/// @param dst Output normalised float byte buffer.
/// @param x Input float byte buffer.
/// @param weight Per-element scale weight byte buffer.
/// @param count Number of float elements.
/// @param eps Small positive constant for numerical stability.
/// @throws None (noexcept).
void rmsNorm(std::vector<std::byte>& dst, const std::vector<std::byte>& x, const std::vector<std::byte>& weight,
    std::size_t count, float eps) noexcept;

/// @brief Batched weighted RMS normalisation (`COMP-003`, `COMP-005`).
/// @param args Batched RMS normalisation arguments.
/// @throws None (noexcept).
void rmsNormBatch(const ::generic::RmsNormBatchArgs& args) noexcept;

/// @brief Elementwise `dst[i] = silu(gate[i]) * up[i]` (`COMP-003`, `COMP-005`).
/// @param dst Output float byte buffer.
/// @param gate Gate input float byte buffer.
/// @param up Up-projection input float byte buffer.
/// @param count Number of float elements.
/// @throws None (noexcept).
void siluMul(std::vector<std::byte>& dst, const std::vector<std::byte>& gate, const std::vector<std::byte>& up,
    std::size_t count) noexcept;

/// @brief Numerically stable softmax (`COMP-003`, `COMP-005`).
/// @param dst Output probability float byte buffer.
/// @param x Input logit float byte buffer.
/// @param count Number of float elements.
/// @throws None (noexcept).
void softmax(std::vector<std::byte>& dst, const std::vector<std::byte>& x, std::size_t count) noexcept;

/// @brief Rotary positional embedding over a single token (`COMP-003`, `COMP-005`).
/// @param args Single-token RoPE arguments.
/// @throws None (noexcept).
void rope(const ::generic::RopeArgs& args) noexcept;

/// @brief Batched rotary positional embedding (`COMP-003`, `COMP-005`).
/// @param args Batched RoPE arguments.
/// @throws None (noexcept).
void ropeBatch(const ::generic::RopeBatchArgs& args) noexcept;

/// @brief Appends one K/V token slice into contiguous caches (`COMP-003`, `COMP-005`).
/// @param args Single-token KV cache append arguments.
/// @throws None (noexcept).
void kvCacheAppend(const ::generic::KvAppendArgs& args) noexcept;

/// @brief Appends a batch of K/V slices into contiguous caches (`COMP-003`, `COMP-005`).
/// @param args Batched KV cache append arguments.
/// @throws None (noexcept).
void kvCacheAppendBatch(const ::generic::KvAppendBatchArgs& args) noexcept;

/// @brief Causal grouped-query attention for one decode token (`COMP-003`, `COMP-005`).
/// @param args Single-token GQA attention arguments.
/// @throws std::bad_alloc when the temporary attention scores vector fails to allocate.
void gqaAttention(const ::generic::GqaArgs& args);

/// @brief Batched causal grouped-query attention (`COMP-003`, `COMP-005`).
/// @param args Batched GQA attention arguments.
/// @throws std::bad_alloc when the temporary attention scores vector fails to allocate.
void gqaAttentionBatch(const ::generic::GqaBatchArgs& args);

/// @brief Finds the index of the maximum float value (first index wins ties) (`COMP-003`, `COMP-005`).
/// @param logits Input logit float byte buffer.
/// @param count Number of float elements.
/// @return Argmax element index.
/// @throws None (noexcept).
[[nodiscard]] std::uint32_t argmax(const std::vector<std::byte>& logits, std::size_t count) noexcept;

/// @brief Copies a contiguous float slice `[srcOffset, srcOffset + count)` (`COMP-001`, `COMP-005`).
/// @param dst Output float byte buffer.
/// @param src Source float byte buffer.
/// @param srcOffset Starting float element index in `src`.
/// @param count Number of float elements to copy.
/// @throws None (noexcept).
void copyFloatSlice(
    std::vector<std::byte>& dst, const std::vector<std::byte>& src, std::size_t srcOffset, std::size_t count) noexcept;

} // namespace generic
