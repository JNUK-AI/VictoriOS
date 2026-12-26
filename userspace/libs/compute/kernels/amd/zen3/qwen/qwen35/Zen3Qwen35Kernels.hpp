#pragma once

// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / COMP-003, COMP-005.
#include "generic/KernelArgs.hpp"
#include "x86_64/generic/ThreadPool.hpp"

#include <cstddef>
#include <span>
#include <vector>

/// @brief AMD Zen 3 (AVX2 + FMA3) kernels specific to `Qwen3.5-4B` (`amd/zen3/qwen/qwen35/`).
namespace amd::zen3::qwen::qwen35 {

/// @brief Multi-threaded per-head AVX2+FMA3 Gated DeltaNet single-token update (`COMP-003`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Single-step Gated DeltaNet arguments.
/// @throws None (noexcept).
void gatedDeltaNetStep(x86_64::generic::ThreadPool& pool, const ::generic::DeltaNetStepArgs& args) noexcept;

/// @brief Multi-threaded per-head AVX2+FMA3 batched Gated DeltaNet update (`COMP-003`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Batched Gated DeltaNet arguments.
/// @throws None (noexcept).
void gatedDeltaNetBatch(x86_64::generic::ThreadPool& pool, const ::generic::DeltaNetBatchArgs& args) noexcept;

/// @brief Multi-threaded per-head AVX2+FMA3 batched Gated DeltaNet update with MTP rollback snapshots (`COMP-003`,
/// `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Batched Gated DeltaNet snapshot arguments.
/// @throws None (noexcept).
void gatedDeltaNetBatchSnap(x86_64::generic::ThreadPool& pool, const ::generic::DeltaNetSnapArgs& args) noexcept;

} // namespace amd::zen3::qwen::qwen35
