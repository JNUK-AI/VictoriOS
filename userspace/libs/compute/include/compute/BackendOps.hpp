#pragma once

#include "compute/BackendParams.hpp"
#include "compute/BackendTypes.hpp"

/// @brief Extended compute-backend operator contracts for MoE, precision conversion, and sparse attention.
namespace compute {

/// @brief Base contract class declaring Sparse MoE, precision conversion, and sparse attention operations.
/// @satisfies COMP-001-09
class BackendOps {
public:
    /// @brief Virtual destructor releasing backend operator resources.
    virtual ~BackendOps() noexcept = default;
    /// @brief Default constructor for derived backend interfaces.
    BackendOps() noexcept = default;
    /// @brief Deleted copy constructor.
    BackendOps(const BackendOps&) = delete;
    /// @brief Deleted copy assignment operator.
    BackendOps& operator=(const BackendOps&) = delete;
    /// @brief Deleted move constructor.
    BackendOps(BackendOps&&) = delete;
    /// @brief Deleted move assignment operator.
    BackendOps& operator=(BackendOps&&) = delete;

    /// @param params MoE top-K router parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> moeTopKRouter(const MoeTopKRouterParams& params) noexcept = 0;

    /// @brief Executes expert-indexed matrix-vector products in a single dispatch (`REQ-019`).
    /// @param params MoE matrix-vector parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> moeMatVec(const MoeMatVecParams& params) noexcept = 0;

    /// @brief Executes expert-indexed Sparse MoE GEMV with tiered VRAM and host remap (`REQ-008`, `REQ-019`,
    /// `COMP-002`).
    /// @param params Tiered MoE matrix-vector parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> moeMatVecTiered(const MoeMatVecTieredParams& params) noexcept
    {
        (void)params;
        return std::unexpected(ErrorCode::NotSupported);
    }

    /// @brief Executes fused expert-indexed SwiGLU with tiered VRAM and host remap (`REQ-008`, `REQ-019`, `COMP-002`).
    /// @param params Tiered fused MoE SwiGLU parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> moeFusedSwiGluTiered(
        const MoeFusedSwiGluTieredParams& params) noexcept
    {
        (void)params;
        return std::unexpected(ErrorCode::NotSupported);
    }

    /// @brief Combines weighted routed expert outputs with the sigmoid-gated shared expert (`REQ-019`).
    /// @param params MoE weighted combination parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> moeWeightedCombine(
        const MoeWeightedCombineParams& params) noexcept = 0;

    /// @brief Executes fused expert-indexed SwiGLU projection `silu(gate * x) * (up * x)` (`REQ-008`, `REQ-019`).
    /// @param params Fused MoE SwiGLU parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> moeFusedSwiGlu(const MoeFusedSwiGluParams& params) noexcept
        = 0;

    /// @brief Builds a CSR expert-to-slot schedule grouping active MoE slots by expert ID (`REQ-008`, `REQ-019`,
    /// `COMP-003`).
    /// @param expertOffsets Output CSR offset buffer of length `numExperts + 1`.
    /// @param sortedSlots Output slot index buffer grouped by expert ID.
    /// @param expertIds Input expert ID buffer of length `activeCount`.
    /// @param activeCount Number of active routed expert slots.
    /// @param numExperts Total number of experts in the layer.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> moeBuildExpertSchedule(BufferId expertOffsets,
        BufferId sortedSlots, BufferId expertIds, std::size_t activeCount, std::size_t numExperts) noexcept = 0;

    /// @brief Executes expert-grouped fused SwiGLU projection `silu(gate * x) * (up * x)` (`REQ-008`, `REQ-019`,
    /// `COMP-002`).
    /// @param params Grouped fused MoE SwiGLU parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> moeGroupedFusedSwiGlu(
        const MoeGroupedFusedSwiGluParams& params) noexcept = 0;

    /// @brief Executes expert-grouped matrix multiplication (`REQ-008`, `REQ-019`, `COMP-002`).
    /// @param params Grouped MoE matrix multiplication parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> moeGroupedMatMul(const MoeGroupedMatMulParams& params) noexcept
        = 0;

    /// @brief Submits all queued commands to the device without blocking the host (`REQ-008`, `REQ-019`, `COMP-003`).
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> flush() noexcept = 0;

    /// @brief Converts a contiguous FP32 vector to IEEE-754 binary16 on device (`REQ-008`, `REQ-019`, `COMP-003`).
    /// @param dstF16 Output binary16 buffer handle.
    /// @param srcF32 Input FP32 buffer handle.
    /// @param count Number of elements to convert.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> f32ToF16(
        BufferId dstF16, BufferId srcF32, std::size_t count) noexcept = 0;

    /// @brief Converts a contiguous IEEE-754 binary16 vector to FP32 on device (`REQ-008`, `REQ-019`, `COMP-003`).
    /// @param dstF32 Output FP32 buffer handle.
    /// @param srcF16 Input binary16 buffer handle.
    /// @param count Number of elements to convert.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> f16ToF32(
        BufferId dstF32, BufferId srcF16, std::size_t count) noexcept = 0;

    /// @brief Fuses per-head RMSNorm and partial NeoX RoPE into one dispatch (`REQ-008`, `REQ-009`, `REQ-019`,
    /// `COMP-003`).
    /// @param params Fused per-head RMSNorm and RoPE parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> headRmsNormRope(const HeadRmsNormRopeParams& params) noexcept
        = 0;

    /// @brief Splits interleaved pairs of contiguous `halfWidth`-float segments into two output buffers (`REQ-009`,
    /// `COMP-003`).
    /// @param firstOut Destination buffer for the first half of each group.
    /// @param secondOut Destination buffer for the second half of each group.
    /// @param src Source interleaved buffer.
    /// @param numGroups Number of interleaved groups.
    /// @param halfWidth Float element count in each half of a group.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> splitInterleaved(
        BufferId firstOut, BufferId secondOut, BufferId src, std::size_t numGroups, std::size_t halfWidth) noexcept = 0;

    /// @brief Fuses interleaved Q/gate split with per-head RMSNorm and partial NeoX RoPE (`REQ-008`, `REQ-019`,
    /// `COMP-003`).
    /// @param params Fused query split, normalisation, and RoPE parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> qSplitNormRope(const QSplitNormRopeParams& params) noexcept
    {
        const std::expected<void, ErrorCode> ok = splitInterleaved(
            params.qOut, params.qGateOut, params.qFull, params.batch * params.numHeads, params.headDim);
        if (!ok) {
            return ok;
        }
        return headRmsNormRope({ params.qOut, params.qOut, params.qNormWeight, params.numHeads, params.headDim,
            params.posStart, params.freqBase, params.rotaryDim, params.batch, params.eps });
    }

    /// @brief Fuses K RMSNorm, partial NeoX RoPE, and quantised K/V cache append (`REQ-008`, `REQ-009`, `REQ-019`,
    /// `COMP-003`).
    /// @param params Fused K normalisation, RoPE, and KV store parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> kNormRopeKvStore(const KNormRopeKvStoreParams& params) noexcept
        = 0;

    /// @brief Concatenates repeated token embeddings and per-stream hidden states for Qwen4 MTP (`REQ-008`, `REQ-019`,
    /// `COMP-003`).
    /// @param params MTP Hyper-Connection concatenation parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> mtpConcatHc(const MtpConcatHcParams& params) noexcept = 0;

    /// @brief Updates the raw QSA indexer key ring and pools newly completed key blocks (`REQ-008`, `REQ-019`,
    /// `COMP-003`).
    /// @param params QSA key append and pooling parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> qsaAppendAndPoolKeys(
        const QsaAppendAndPoolKeysParams& params) noexcept = 0;

    /// @brief Scores pooled QSA indexer keys and emits ascending selected KV positions (`REQ-008`, `REQ-019`,
    /// `COMP-003`).
    /// @param params QSA scoring and top-K selection parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> qsaScoreAndSelectTopK(
        const QsaScoreAndSelectTopKParams& params) noexcept = 0;

    /// @brief Single-query sparse Grouped Query Attention gathering selected KV positions (`REQ-008`, `REQ-019`,
    /// `COMP-003`).
    /// @param params Single-token sparse GQA attention parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> gqaAttentionSparse(const GqaAttentionSparseParams& params) = 0;

    /// @brief Batched sparse Grouped Query Attention gathering selected KV positions per token (`REQ-008`, `REQ-019`,
    /// `COMP-003`).
    /// @param params Batched sparse GQA attention parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> gqaAttentionBatchSparse(
        const GqaAttentionBatchSparseParams& params) = 0;
};

} // namespace compute
