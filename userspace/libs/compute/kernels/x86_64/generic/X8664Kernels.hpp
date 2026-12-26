#pragma once

// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / COMP-002, COMP-003, COMP-005.
#include "generic/KernelArgs.hpp"
#include "x86_64/generic/ThreadPool.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

/// @brief Baseline x86-64 kernels using mandatory System V AMD64 SSE2 and `std::thread` (`x86_64/generic/`).
namespace x86_64::generic {

/// @brief Returns `true` when compiled for an x86-64 target with mandatory SSE2 support (`COMP-005`).
/// @return `true` on `__x86_64__` / `_M_X64`, `false` otherwise.
/// @throws None (noexcept).
[[nodiscard]] bool isAvailable() noexcept;

/// @brief SSE2 + multi-threaded F32 matrix-vector product (`COMP-002`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Matrix-vector multiplication arguments.
/// @throws None (noexcept).
void matVecF32(ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept;

/// @brief SSE2 + multi-threaded Q4_K matrix-vector product (`COMP-002`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Matrix-vector multiplication arguments.
/// @throws None (noexcept).
void matVecQ4K(ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept;

/// @brief SSE2 + multi-threaded Q5_K matrix-vector product (`COMP-002`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Matrix-vector multiplication arguments.
/// @throws None (noexcept).
void matVecQ5K(ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept;

/// @brief SSE2 + multi-threaded Q6_K matrix-vector product (`COMP-002`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Matrix-vector multiplication arguments.
/// @throws None (noexcept).
void matVecQ6K(ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept;

/// @brief SSE2 + multi-threaded Q8_0 matrix-vector product (`COMP-002`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Matrix-vector multiplication arguments.
/// @throws None (noexcept).
void matVecQ80(ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept;

/// @brief SSE2 + multi-threaded F32 batched matrix multiplication (`COMP-002`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Batched matrix multiplication arguments.
/// @throws None (noexcept).
void matMatF32(ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept;

/// @brief SSE2 + multi-threaded Q4_K batched matrix multiplication (`COMP-002`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Batched matrix multiplication arguments.
/// @throws None (noexcept).
void matMatQ4K(ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept;

/// @brief SSE2 + multi-threaded Q5_K batched matrix multiplication (`COMP-002`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Batched matrix multiplication arguments.
/// @throws None (noexcept).
void matMatQ5K(ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept;

/// @brief SSE2 + multi-threaded Q6_K batched matrix multiplication (`COMP-002`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Batched matrix multiplication arguments.
/// @throws None (noexcept).
void matMatQ6K(ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept;

/// @brief SSE2 + multi-threaded Q8_0 batched matrix multiplication (`COMP-002`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Batched matrix multiplication arguments.
/// @throws None (noexcept).
void matMatQ80(ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept;

/// @brief SSE2 + multi-threaded fused Q4_K SwiGLU projection (`COMP-002`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Fused SwiGLU projection arguments.
/// @throws None (noexcept).
void fusedSwiGluQ4K(ThreadPool& pool, const ::generic::FusedSwiGluArgs& args) noexcept;

/// @brief SSE2 weighted RMS normalisation over a single vector (`COMP-003`, `COMP-005`).
/// @param dst Output normalised float byte buffer.
/// @param x Input float byte buffer.
/// @param weight Per-element scale weight byte buffer.
/// @param count Number of float elements.
/// @param eps Small positive constant for numerical stability.
/// @throws None (noexcept).
void rmsNorm(std::vector<std::byte>& dst, const std::vector<std::byte>& x, const std::vector<std::byte>& weight,
    std::size_t count, float eps) noexcept;

/// @brief SSE2 + multi-threaded batched weighted RMS normalisation (`COMP-003`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Batched RMS normalisation arguments.
/// @throws None (noexcept).
void rmsNormBatch(ThreadPool& pool, const ::generic::RmsNormBatchArgs& args) noexcept;

/// @brief SSE2 + multi-threaded single-token causal GQA attention (`COMP-003`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Single-token GQA attention arguments.
/// @throws None (noexcept).
void gqaAttention(ThreadPool& pool, const ::generic::GqaArgs& args) noexcept;

/// @brief SSE2 + multi-threaded batched causal GQA attention (`COMP-003`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Batched GQA attention arguments.
/// @throws None (noexcept).
void gqaAttentionBatch(ThreadPool& pool, const ::generic::GqaBatchArgs& args) noexcept;

/// @brief SSE2/multi-threaded argmax over logits (`COMP-003`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param logits Input logit float byte buffer.
/// @param count Number of float elements.
/// @return Index of maximum value (first index wins ties).
/// @throws None (noexcept).
[[nodiscard]] std::uint32_t argmax(ThreadPool& pool, const std::vector<std::byte>& logits, std::size_t count) noexcept;

} // namespace x86_64::generic
