#pragma once

// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / COMP-002, COMP-005.
#include "generic/KernelArgs.hpp"
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace generic {

/// @brief Scalar F32 matrix-vector product `dst = weights * vec` (`COMP-002`, `COMP-005`).
/// @param dst Output float byte buffer.
/// @param weights Row-major F32 weight matrix byte buffer.
/// @param vec Input float vector byte buffer.
/// @param rows Number of matrix rows.
/// @param cols Number of matrix columns.
/// @throws None (noexcept).
void matVecF32(std::vector<std::byte>& dst, const std::vector<std::byte>& weights, const std::vector<std::byte>& vec,
    std::size_t rows, std::size_t cols) noexcept;

/// @brief Scalar Q4_K matrix-vector product (`COMP-002`, `COMP-005`).
/// @param dst Output float byte buffer.
/// @param weights Quantised Q4_K weight matrix byte buffer.
/// @param vec Input float vector byte buffer.
/// @param rows Number of matrix rows.
/// @param cols Number of matrix columns.
/// @throws None (noexcept).
void matVecQ4K(std::vector<std::byte>& dst, const std::vector<std::byte>& weights, const std::vector<std::byte>& vec,
    std::size_t rows, std::size_t cols) noexcept;

/// @brief Scalar Q5_K matrix-vector product (`COMP-002`, `COMP-005`).
/// @param dst Output float byte buffer.
/// @param weights Quantised Q5_K weight matrix byte buffer.
/// @param vec Input float vector byte buffer.
/// @param rows Number of matrix rows.
/// @param cols Number of matrix columns.
/// @throws None (noexcept).
void matVecQ5K(std::vector<std::byte>& dst, const std::vector<std::byte>& weights, const std::vector<std::byte>& vec,
    std::size_t rows, std::size_t cols) noexcept;

/// @brief Scalar Q6_K matrix-vector product (`COMP-002`, `COMP-005`).
/// @param dst Output float byte buffer.
/// @param weights Quantised Q6_K weight matrix byte buffer.
/// @param vec Input float vector byte buffer.
/// @param rows Number of matrix rows.
/// @param cols Number of matrix columns.
/// @throws None (noexcept).
void matVecQ6K(std::vector<std::byte>& dst, const std::vector<std::byte>& weights, const std::vector<std::byte>& vec,
    std::size_t rows, std::size_t cols) noexcept;

/// @brief Scalar Q8_0 matrix-vector product (`COMP-002`, `COMP-005`).
/// @param dst Output float byte buffer.
/// @param weights Quantised Q8_0 weight matrix byte buffer.
/// @param vec Input float vector byte buffer.
/// @param rows Number of matrix rows.
/// @param cols Number of matrix columns.
/// @throws None (noexcept).
void matVecQ80(std::vector<std::byte>& dst, const std::vector<std::byte>& weights, const std::vector<std::byte>& vec,
    std::size_t rows, std::size_t cols) noexcept;

/// @brief Scalar F32 batched matrix multiplication (`COMP-002`, `COMP-005`).
/// @param args Batched matrix multiplication arguments.
/// @throws None (noexcept).
void matMatF32(const ::generic::MatMatArgs& args) noexcept;

/// @brief Scalar Q4_K batched matrix multiplication (`COMP-002`, `COMP-005`).
/// @param args Batched matrix multiplication arguments.
/// @throws None (noexcept).
void matMatQ4K(const ::generic::MatMatArgs& args) noexcept;

/// @brief Scalar Q5_K batched matrix multiplication (`COMP-002`, `COMP-005`).
/// @param args Batched matrix multiplication arguments.
/// @throws None (noexcept).
void matMatQ5K(const ::generic::MatMatArgs& args) noexcept;

/// @brief Scalar Q6_K batched matrix multiplication (`COMP-002`, `COMP-005`).
/// @param args Batched matrix multiplication arguments.
/// @throws None (noexcept).
void matMatQ6K(const ::generic::MatMatArgs& args) noexcept;

/// @brief Scalar Q8_0 batched matrix multiplication (`COMP-002`, `COMP-005`).
/// @param args Batched matrix multiplication arguments.
/// @throws None (noexcept).
void matMatQ80(const ::generic::MatMatArgs& args) noexcept;

/// @brief Scalar fused Q4_K SwiGLU projection `silu(gate * vec) * (up * vec)` (`COMP-002`, `COMP-005`).
/// @param args Fused SwiGLU projection arguments.
/// @throws None (noexcept).
void fusedSwiGluQ4K(const ::generic::FusedSwiGluArgs& args) noexcept;

/// @brief Single-token F32 embedding lookup (`COMP-002`, `COMP-005`).
/// @param dst Output float byte buffer.
/// @param emb Embedding table byte buffer.
/// @param tokenId Zero-based token row index.
/// @param cols Embedding dimension.
/// @throws None (noexcept).
void embeddingLookupF32(
    std::vector<std::byte>& dst, const std::vector<std::byte>& emb, std::size_t tokenId, std::size_t cols) noexcept;

/// @brief Single-token Q4_K embedding lookup (`COMP-002`, `COMP-005`).
/// @param dst Output float byte buffer.
/// @param emb Quantised Q4_K embedding table byte buffer.
/// @param tokenId Zero-based token row index.
/// @param cols Embedding dimension.
/// @throws None (noexcept).
void embeddingLookupQ4K(
    std::vector<std::byte>& dst, const std::vector<std::byte>& emb, std::size_t tokenId, std::size_t cols) noexcept;

/// @brief Single-token Q5_K embedding lookup (`COMP-002`, `COMP-005`).
/// @param dst Output float byte buffer.
/// @param emb Quantised Q5_K embedding table byte buffer.
/// @param tokenId Zero-based token row index.
/// @param cols Embedding dimension.
/// @throws None (noexcept).
void embeddingLookupQ5K(
    std::vector<std::byte>& dst, const std::vector<std::byte>& emb, std::size_t tokenId, std::size_t cols) noexcept;

/// @brief Single-token Q6_K embedding lookup (`COMP-002`, `COMP-005`).
/// @param dst Output float byte buffer.
/// @param emb Quantised Q6_K embedding table byte buffer.
/// @param tokenId Zero-based token row index.
/// @param cols Embedding dimension.
/// @throws None (noexcept).
void embeddingLookupQ6K(
    std::vector<std::byte>& dst, const std::vector<std::byte>& emb, std::size_t tokenId, std::size_t cols) noexcept;

/// @brief Batched F32 embedding lookup (`COMP-002`, `COMP-005`).
/// @param dst Output float byte buffer.
/// @param emb Embedding table byte buffer.
/// @param tokenIds Sequence of token row indices.
/// @param cols Embedding dimension.
/// @throws None (noexcept).
void embeddingLookupBatchF32(std::vector<std::byte>& dst, const std::vector<std::byte>& emb,
    std::span<const std::uint32_t> tokenIds, std::size_t cols) noexcept;

/// @brief Batched Q4_K embedding lookup (`COMP-002`, `COMP-005`).
/// @param dst Output float byte buffer.
/// @param emb Quantised Q4_K embedding table byte buffer.
/// @param tokenIds Sequence of token row indices.
/// @param cols Embedding dimension.
/// @throws None (noexcept).
void embeddingLookupBatchQ4K(std::vector<std::byte>& dst, const std::vector<std::byte>& emb,
    std::span<const std::uint32_t> tokenIds, std::size_t cols) noexcept;

/// @brief Batched Q5_K embedding lookup (`COMP-002`, `COMP-005`).
/// @param dst Output float byte buffer.
/// @param emb Quantised Q5_K embedding table byte buffer.
/// @param tokenIds Sequence of token row indices.
/// @param cols Embedding dimension.
/// @throws None (noexcept).
void embeddingLookupBatchQ5K(std::vector<std::byte>& dst, const std::vector<std::byte>& emb,
    std::span<const std::uint32_t> tokenIds, std::size_t cols) noexcept;

/// @brief Batched Q6_K embedding lookup (`COMP-002`, `COMP-005`).
/// @param dst Output float byte buffer.
/// @param emb Quantised Q6_K embedding table byte buffer.
/// @param tokenIds Sequence of token row indices.
/// @param cols Embedding dimension.
/// @throws None (noexcept).
void embeddingLookupBatchQ6K(std::vector<std::byte>& dst, const std::vector<std::byte>& emb,
    std::span<const std::uint32_t> tokenIds, std::size_t cols) noexcept;

} // namespace generic
