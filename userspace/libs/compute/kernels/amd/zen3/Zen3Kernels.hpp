#pragma once

// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / COMP-002, COMP-003, COMP-005.
#include "compute/BackendTypes.hpp"
#include "generic/KernelArgs.hpp"
#include "x86_64/generic/ThreadPool.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

/// @brief AMD Zen 3 (Family 19h) optimised kernels using AVX2, FMA3, and F16C (`amd/zen3/`).
namespace amd::zen3 {

/// @brief Runtime-probed CPU vendor, family, and SIMD feature flags (`COMP-005`).
/// @satisfies COMP-005-07
struct CpuFeatures {
    std::string vendor; ///< CPUID vendor string (e.g., `"AuthenticAMD"`, `"GenuineIntel"`).
    std::uint32_t family { 0 }; ///< Effective CPUID family (base + extended).
    bool hasSse2 { false }; ///< `true` when SSE2 is supported.
    bool hasAvx2 { false }; ///< `true` when AVX2 is supported.
    bool hasFma { false }; ///< `true` when FMA3 is supported.
    bool hasF16c { false }; ///< `true` when F16C is supported.
    bool osSupportsAvx { false }; ///< `true` when OSXSAVE and `XCR0[2:1] == 0b11` are enabled.
};

/// @brief Queries host CPU vendor, family, and SIMD features via CPUID and XGETBV (`COMP-005`).
/// @return Populated `CpuFeatures` on x86-64 hosts, or empty defaults elsewhere.
/// @throws std::bad_alloc when assigning the vendor string fails.
[[nodiscard]] CpuFeatures queryHostCpuFeatures();

/// @brief Selects the best CPU kernel profile matching `features` (`COMP-005`).
/// @details Returns `"amd/zen3"` for `AuthenticAMD` Family `>= 0x19` with AVX2 + FMA3 + F16C + OS AVX
///          support, `"x86_64/generic"` when SSE2 is present, or `"generic"` otherwise.
/// @param features Runtime-probed CPU vendor, family, and SIMD feature flags.
/// @return Profile identifier (`"amd/zen3"`, `"x86_64/generic"`, or `"generic"`).
/// @throws None (noexcept).
[[nodiscard]] std::string_view detectCpuProfile(const CpuFeatures& features) noexcept;

/// @brief Returns `true` when the host supports the `amd/zen3` AVX2+FMA3+F16C kernel tier (`COMP-005`).
/// @return `true` when compiled for x86-64 and runtime CPUID/XGETBV detects Zen 3+.
/// @throws None (noexcept).
[[nodiscard]] bool isAvailable() noexcept;

/// @brief AVX2+FMA3 F32 matrix-vector product (`COMP-002`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Matrix-vector multiplication arguments.
/// @throws None (noexcept).
void matVecF32(x86_64::generic::ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept;

/// @brief Fused AVX2+FMA3+F16C Q4_K matrix-vector product (`COMP-002`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Matrix-vector multiplication arguments.
/// @throws None (noexcept).
void matVecQ4K(x86_64::generic::ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept;

/// @brief Fused AVX2+FMA3+F16C Q5_K matrix-vector product (`COMP-002`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Matrix-vector multiplication arguments.
/// @throws None (noexcept).
void matVecQ5K(x86_64::generic::ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept;

/// @brief Fused AVX2+FMA3+F16C Q6_K matrix-vector product (`COMP-002`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Matrix-vector multiplication arguments.
/// @throws None (noexcept).
void matVecQ6K(x86_64::generic::ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept;

/// @brief Fused AVX2+FMA3+F16C Q8_0 matrix-vector product (`COMP-002`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Matrix-vector multiplication arguments.
/// @throws None (noexcept).
void matVecQ80(x86_64::generic::ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept;

/// @brief AVX2+FMA3 4-token-tiled F32 batched matrix multiplication (`COMP-002`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Batched matrix multiplication arguments.
/// @throws None (noexcept).
void matMatF32(x86_64::generic::ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept;

/// @brief Fused AVX2+FMA3+F16C 4-token-tiled Q4_K batched matrix multiplication (`COMP-002`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Batched matrix multiplication arguments.
/// @throws None (noexcept).
void matMatQ4K(x86_64::generic::ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept;

/// @brief Fused AVX2+FMA3+F16C 4-token-tiled Q5_K batched matrix multiplication (`COMP-002`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Batched matrix multiplication arguments.
/// @throws None (noexcept).
void matMatQ5K(x86_64::generic::ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept;

/// @brief Fused AVX2+FMA3+F16C 4-token-tiled Q6_K batched matrix multiplication (`COMP-002`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Batched matrix multiplication arguments.
/// @throws None (noexcept).
void matMatQ6K(x86_64::generic::ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept;

/// @brief Fused AVX2+FMA3+F16C 4-token-tiled Q8_0 batched matrix multiplication (`COMP-002`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Batched matrix multiplication arguments.
/// @throws None (noexcept).
void matMatQ80(x86_64::generic::ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept;

/// @brief Fused single-pass AVX2+FMA3+F16C Q4_K SwiGLU projection (`COMP-002`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Fused SwiGLU projection arguments.
/// @throws None (noexcept).
void fusedSwiGluQ4K(x86_64::generic::ThreadPool& pool, const ::generic::FusedSwiGluArgs& args) noexcept;

/// @brief AVX2+FMA3 weighted RMS normalisation over a single vector (`COMP-003`, `COMP-005`).
/// @param dst Output normalised float byte buffer.
/// @param x Input float byte buffer.
/// @param weight Per-element scale weight byte buffer.
/// @param count Number of float elements.
/// @param eps Small positive constant for numerical stability.
/// @throws None (noexcept).
void rmsNorm(std::vector<std::byte>& dst, const std::vector<std::byte>& x, const std::vector<std::byte>& weight,
    std::size_t count, float eps) noexcept;

/// @brief AVX2+FMA3 multi-threaded batched weighted RMS normalisation (`COMP-003`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Batched RMS normalisation arguments.
/// @throws None (noexcept).
void rmsNormBatch(x86_64::generic::ThreadPool& pool, const ::generic::RmsNormBatchArgs& args) noexcept;

/// @brief AVX2+FMA3 multi-threaded split-half batched RoPE (`COMP-003`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Batched RoPE arguments.
/// @throws None (noexcept).
void ropeBatch(x86_64::generic::ThreadPool& pool, const ::generic::RopeBatchArgs& args) noexcept;

/// @brief AVX2+FMA3 multi-threaded per-head RMS normalisation (`COMP-003`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Per-head RMS normalisation arguments.
/// @throws None (noexcept).
void headRmsNorm(x86_64::generic::ThreadPool& pool, const ::generic::HeadRmsNormArgs& args) noexcept;

/// @brief AVX2+FMA3 multi-threaded fused residual add and RMS normalisation (`COMP-003`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Batched fused add+RMSNorm arguments.
/// @throws None (noexcept).
void addRmsNormBatch(x86_64::generic::ThreadPool& pool, const ::generic::AddRmsNormBatchArgs& args) noexcept;

/// @brief Multi-threaded chunked SiLU multiply (`COMP-003`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param dst Output float byte buffer.
/// @param gate Gate activation float byte buffer.
/// @param up Up activation float byte buffer.
/// @param count Total float element count.
/// @throws None (noexcept).
void siluMul(x86_64::generic::ThreadPool& pool, std::vector<std::byte>& dst, const std::vector<std::byte>& gate,
    const std::vector<std::byte>& up, std::size_t count) noexcept;

/// @brief Backing buffer references for `amd::zen3::packedCausalAttention` (`COMP-005-07`).
/// @satisfies COMP-005-07
struct PackedCausalAttnBuffers {
    std::vector<std::byte>& out; ///< Output buffer `[totalTokens, numQHeads, headDim]`.
    std::vector<std::byte>& q; ///< In-place query buffer `[totalTokens, numQHeads, headDim]`.
    std::vector<std::byte>& k; ///< In-place key buffer `[totalTokens, numKVHeads, headDim]`.
    const std::vector<std::byte>& v; ///< Value buffer `[totalTokens, numKVHeads, headDim]`.
    const std::vector<std::byte>& qNorm; ///< Per-head Q RMSNorm weights `[headDim]`.
    const std::vector<std::byte>& kNorm; ///< Per-head K RMSNorm weights `[headDim]`.
};

/// @brief Zero-copy span-aware causal GQA attention with in-place query/key RMSNorm and RoPE (`COMP-005-07`).
/// @param pool Worker thread pool.
/// @param bufs Resolved backing buffers.
/// @param params Spans and hyperparameters.
/// @param totalTokens Total token count across `params.spans`.
/// @return Empty expected on success, `NotSupported` without AVX2, or `BackendFailure` on allocation error.
/// @throws None (noexcept).
[[nodiscard]] std::expected<void, compute::ErrorCode> packedCausalAttention(x86_64::generic::ThreadPool& pool,
    PackedCausalAttnBuffers& bufs, const compute::PackedCausalAttnParams& params, std::size_t totalTokens) noexcept;

/// @brief AVX2+FMA3 multi-threaded single-token causal GQA attention (`COMP-003`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Single-token GQA attention arguments.
/// @throws None (noexcept).
void gqaAttention(x86_64::generic::ThreadPool& pool, const ::generic::GqaArgs& args) noexcept;

/// @brief AVX2+FMA3 multi-threaded batched causal GQA attention (`COMP-003`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param args Batched GQA attention arguments.
/// @throws None (noexcept).
void gqaAttentionBatch(x86_64::generic::ThreadPool& pool, const ::generic::GqaBatchArgs& args) noexcept;

/// @brief Parallel argmax over logits (`COMP-003`, `COMP-005`).
/// @param pool Worker thread pool.
/// @param logits Input logit float byte buffer.
/// @param count Number of float elements.
/// @return Index of maximum value (first index wins ties).
/// @throws None (noexcept).
[[nodiscard]] std::uint32_t argmax(
    x86_64::generic::ThreadPool& pool, const std::vector<std::byte>& logits, std::size_t count) noexcept;

/// @brief Fused AVX2+FMA3 F32 single-row dot product (`COMP-002`, `COMP-005`).
/// @param src Pointer to the F32 weight row bytes.
/// @param vec Pointer to the input float vector.
/// @param cols Number of float elements in the row.
/// @return Dot product scalar.
/// @throws None (noexcept).
[[nodiscard]] float dotRowF32(const std::byte* src, const float* vec, std::size_t cols) noexcept;

/// @brief Fused AVX2+FMA3+F16C `Q4_K` single-row dot product (`COMP-002`, `COMP-005`).
/// @param src Pointer to the Q4_K weight row bytes.
/// @param vec Pointer to the input float vector.
/// @param cols Number of float elements in the row.
/// @return Dot product scalar.
/// @throws None (noexcept).
[[nodiscard]] float dotRowQ4K(const std::byte* src, const float* vec, std::size_t cols) noexcept;

/// @brief Fused AVX2+FMA3+F16C `Q5_K` single-row dot product (`COMP-002`, `COMP-005`).
/// @param src Pointer to the Q5_K weight row bytes.
/// @param vec Pointer to the input float vector.
/// @param cols Number of float elements in the row.
/// @return Dot product scalar.
/// @throws None (noexcept).
[[nodiscard]] float dotRowQ5K(const std::byte* src, const float* vec, std::size_t cols) noexcept;

/// @brief Fused AVX2+FMA3+F16C `Q6_K` single-row dot product (`COMP-002`, `COMP-005`).
/// @param src Pointer to the Q6_K weight row bytes.
/// @param vec Pointer to the input float vector.
/// @param cols Number of float elements in the row.
/// @return Dot product scalar.
/// @throws None (noexcept).
[[nodiscard]] float dotRowQ6K(const std::byte* src, const float* vec, std::size_t cols) noexcept;

/// @brief Fused AVX2+FMA3+F16C `Q8_0` single-row dot product (`COMP-002`, `COMP-005`).
/// @param src Pointer to the Q8_0 weight row bytes.
/// @param vec Pointer to the input float vector.
/// @param cols Number of float elements in the row.
/// @return Dot product scalar.
/// @throws None (noexcept).
[[nodiscard]] float dotRowQ80(const std::byte* src, const float* vec, std::size_t cols) noexcept;

/// @brief Fused AVX2+FMA3+F16C `IQ4_XS` single-row dot product (`COMP-002`, `COMP-005`).
/// @param src Pointer to the IQ4_XS weight row bytes.
/// @param vec Pointer to the input float vector.
/// @param cols Number of float elements in the row.
/// @return Dot product scalar.
/// @throws None (noexcept).
[[nodiscard]] float dotRowIQ4XS(const std::byte* src, const float* vec, std::size_t cols) noexcept;

} // namespace amd::zen3
