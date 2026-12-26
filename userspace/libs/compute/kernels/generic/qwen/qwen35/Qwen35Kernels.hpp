#pragma once

// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / COMP-003, COMP-005.
#include "generic/KernelArgs.hpp"
#include <array>
#include <cstddef>
#include <span>
#include <vector>

/// @brief Portable ISO C++23 scalar reference kernels specific to `Qwen3.5-4B` (`generic/qwen/qwen35/`).
namespace generic::qwen::qwen35 {

/// @brief Splits interleaved `[first, second]` groups (`COMP-003`, `COMP-005`).
/// @param firstOut Output byte buffer for the first half of each group.
/// @param secondOut Output byte buffer for the second half of each group.
/// @param src Interleaved input float byte buffer.
/// @param numGroups Number of interleaved groups.
/// @param halfWidth Float element count in each half of a group.
/// @throws None (noexcept).
void splitInterleaved(std::vector<std::byte>& firstOut, std::vector<std::byte>& secondOut,
    const std::vector<std::byte>& src, std::size_t numGroups, std::size_t halfWidth) noexcept;

/// @brief Per-head RMS normalisation (`COMP-003`, `COMP-005`).
/// @param args Per-head RMS normalisation arguments.
/// @throws None (noexcept).
void headRmsNorm(const ::generic::HeadRmsNormArgs& args) noexcept;

/// @brief Elementwise `dst[i] = src[i] * sigmoid(gate[i])` (`COMP-003`, `COMP-005`).
/// @param dst Output float byte buffer.
/// @param src Input float byte buffer.
/// @param gate Gate input float byte buffer.
/// @param count Number of float elements.
/// @throws None (noexcept).
void sigmoidMul(std::vector<std::byte>& dst, const std::vector<std::byte>& src, const std::vector<std::byte>& gate,
    std::size_t count) noexcept;

/// @brief Single-step depthwise causal conv1d + SiLU (`COMP-003`, `COMP-005`).
/// @param args Single-step causal convolution arguments.
/// @throws None (noexcept).
void causalConv1dSilu(const ::generic::CausalConvArgs& args) noexcept;

/// @brief Batched depthwise causal conv1d + SiLU (`COMP-003`, `COMP-005`).
/// @param args Batched causal convolution arguments.
/// @throws None (noexcept).
void causalConv1dSiluBatch(const ::generic::CausalConvBatchArgs& args) noexcept;

/// @brief Batched causal conv1d + SiLU recording intermediate snapshots for MTP rollback (`COMP-003`, `COMP-005`).
/// @param args Batched causal convolution snapshot arguments.
/// @throws None (noexcept).
void causalConv1dSiluBatchSnap(const ::generic::CausalConvSnapArgs& args) noexcept;

/// @brief Prepares Q, K, V, decay, and beta tensors for Gated DeltaNet (`COMP-003`, `COMP-005`).
/// @param args Gated DeltaNet preparation arguments.
/// @throws None (noexcept).
void deltaNetPrepare(const ::generic::DeltaNetPrepareArgs& args) noexcept;

/// @brief Batched Gated DeltaNet tensor preparation (`COMP-003`, `COMP-005`).
/// @param args Batched Gated DeltaNet preparation arguments.
/// @throws None (noexcept).
void deltaNetPrepareBatch(const ::generic::DeltaNetPrepareArgs& args) noexcept;

/// @brief Single-step Gated DeltaNet state update (`COMP-003`, `COMP-005`).
/// @param args Single-step Gated DeltaNet arguments.
/// @throws None (noexcept).
void gatedDeltaNetStep(const ::generic::DeltaNetStepArgs& args) noexcept;

/// @brief Batched Gated DeltaNet state update (`COMP-003`, `COMP-005`).
/// @param args Batched Gated DeltaNet arguments.
/// @throws None (noexcept).
void gatedDeltaNetBatch(const ::generic::DeltaNetBatchArgs& args) noexcept;

/// @brief Batched Gated DeltaNet state update recording intermediate snapshots for MTP rollback (`COMP-003`,
/// `COMP-005`).
/// @param args Batched Gated DeltaNet snapshot arguments.
/// @throws None (noexcept).
void gatedDeltaNetBatchSnap(const ::generic::DeltaNetSnapArgs& args) noexcept;

/// @brief Per-head RMSNorm multiplied by `silu(gate)` (`COMP-003`, `COMP-005`).
/// @param args Gated RMS normalisation arguments.
/// @throws None (noexcept).
void gatedRmsNormSilu(const ::generic::GatedRmsNormArgs& args) noexcept;

/// @brief Fused residual add + RMSNorm (`COMP-003`, `COMP-005`).
/// @param args Single-token fused add and RMS normalisation arguments.
/// @throws None (noexcept).
void addRmsNorm(const ::generic::AddRmsNormArgs& args) noexcept;

/// @brief Batched fused residual add + RMSNorm (`COMP-003`, `COMP-005`).
/// @param args Batched fused add and RMS normalisation arguments.
/// @throws None (noexcept).
void addRmsNormBatch(const ::generic::AddRmsNormBatchArgs& args) noexcept;

} // namespace generic::qwen::qwen35
