#pragma once

// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / COMP-002, COMP-003, COMP-005.
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace generic {

/// @brief Arguments for matrix-vector product kernels (`COMP-002`, `COMP-005`).
/// @satisfies COMP-002-01
struct MatVecArgs {
    std::vector<std::byte>& dst; ///< Output vector bytes.
    const std::vector<std::byte>& weights; ///< Row-major weight matrix bytes.
    const std::vector<std::byte>& vec; ///< Input vector bytes.
    std::size_t rows; ///< Output row count.
    std::size_t cols; ///< Inner column count.
};

/// @brief Arguments for batched matrix-matrix product kernels (`COMP-002`, `COMP-005`).
/// @satisfies COMP-002-01
struct MatMatArgs {
    std::vector<std::byte>& dst; ///< Output matrix bytes (`batch * rows`).
    const std::vector<std::byte>& weights; ///< Row-major weight matrix bytes.
    const std::vector<std::byte>& x; ///< Input matrix bytes (`batch * cols`).
    std::size_t rows; ///< Output row count.
    std::size_t cols; ///< Inner column count.
    std::size_t batch; ///< Token batch size.
};

/// @brief Arguments for fused SwiGLU projection kernels (`COMP-002`, `COMP-005`).
/// @satisfies COMP-002-01
struct FusedSwiGluArgs {
    std::vector<std::byte>& dst; ///< Output vector bytes.
    const std::vector<std::byte>& gateWeights; ///< Gate weight matrix bytes.
    const std::vector<std::byte>& upWeights; ///< Up weight matrix bytes.
    const std::vector<std::byte>& vec; ///< Input vector bytes.
    std::size_t rows; ///< Intermediate row count.
    std::size_t cols; ///< Inner column count.
};

/// @brief Arguments for batched RMS normalisation kernels (`COMP-003`, `COMP-005`).
/// @satisfies COMP-002-01
struct RmsNormBatchArgs {
    std::vector<std::byte>& dst; ///< Output batch bytes.
    const std::vector<std::byte>& x; ///< Input batch bytes.
    const std::vector<std::byte>& weight; ///< Scale weight bytes.
    std::size_t count; ///< Vector width per row.
    float eps; ///< Stability epsilon.
    std::size_t batch; ///< Batch row count.
};

/// @brief Arguments for single-token RoPE kernels (`COMP-003`, `COMP-005`).
/// @satisfies COMP-002-01
struct RopeArgs {
    std::vector<std::byte>& dst; ///< Output buffer bytes.
    const std::vector<std::byte>& src; ///< Input buffer bytes.
    std::size_t numHeads; ///< Head count.
    std::size_t headDim; ///< Dimension per head.
    std::size_t position; ///< Sequence position index.
    float thetaBase; ///< RoPE frequency base.
    std::size_t rotaryDim; ///< Rotated prefix width.
};

/// @brief Arguments for batched RoPE kernels (`COMP-003`, `COMP-005`).
/// @satisfies COMP-002-01
struct RopeBatchArgs {
    std::vector<std::byte>& dst; ///< Output buffer bytes.
    const std::vector<std::byte>& src; ///< Input buffer bytes.
    std::size_t numHeads; ///< Head count.
    std::size_t headDim; ///< Dimension per head.
    std::size_t posStart; ///< Starting sequence position.
    std::size_t batch; ///< Token batch size.
    float thetaBase; ///< RoPE frequency base.
    std::size_t rotaryDim; ///< Rotated prefix width.
};

/// @brief Arguments for single-token KV cache append kernels (`COMP-003`, `COMP-005`).
/// @satisfies COMP-002-01
struct KvAppendArgs {
    std::vector<std::byte>& kCache; ///< Key cache bytes.
    std::vector<std::byte>& vCache; ///< Value cache bytes.
    const std::vector<std::byte>& kVec; ///< Key vector bytes.
    const std::vector<std::byte>& vVec; ///< Value vector bytes.
    std::size_t position; ///< Sequence position index.
    std::size_t kvDim; ///< K/V slice width.
};

/// @brief Arguments for batched KV cache append kernels (`COMP-003`, `COMP-005`).
/// @satisfies COMP-002-01
struct KvAppendBatchArgs {
    std::vector<std::byte>& kCache; ///< Key cache bytes.
    std::vector<std::byte>& vCache; ///< Value cache bytes.
    const std::vector<std::byte>& kVec; ///< Key batch bytes.
    const std::vector<std::byte>& vVec; ///< Value batch bytes.
    std::size_t posStart; ///< Starting sequence position.
    std::size_t kvDim; ///< K/V slice width.
    std::size_t batch; ///< Token batch size.
};

/// @brief Arguments for single-token causal GQA attention kernels (`COMP-003`, `COMP-005`).
/// @satisfies COMP-002-01
struct GqaArgs {
    std::vector<std::byte>& out; ///< Output attention buffer bytes.
    const std::vector<std::byte>& q; ///< Query buffer bytes.
    const std::vector<std::byte>& kCache; ///< Key cache bytes.
    const std::vector<std::byte>& vCache; ///< Value cache bytes.
    std::size_t numQHeads; ///< Query head count.
    std::size_t numKVHeads; ///< KV head count.
    std::size_t headDim; ///< Head dimension.
    std::size_t seqLen; ///< Active sequence length.
    float scale; ///< Attention score scale factor.
};

/// @brief Arguments for batched causal GQA attention kernels (`COMP-003`, `COMP-005`).
/// @satisfies COMP-002-01
struct GqaBatchArgs {
    std::vector<std::byte>& out; ///< Output attention batch bytes.
    const std::vector<std::byte>& q; ///< Query batch bytes.
    const std::vector<std::byte>& kCache; ///< Key cache bytes.
    const std::vector<std::byte>& vCache; ///< Value cache bytes.
    std::size_t numQHeads; ///< Query head count.
    std::size_t numKVHeads; ///< KV head count.
    std::size_t headDim; ///< Head dimension.
    std::size_t posStart; ///< Starting cache position.
    std::size_t batch; ///< Token batch size.
    float scale; ///< Attention score scale factor.
};

/// @brief Arguments for per-head RMS normalisation kernels (`COMP-003`, `COMP-005`).
/// @satisfies COMP-002-06
struct HeadRmsNormArgs {
    std::vector<std::byte>& dst; ///< Output buffer bytes.
    const std::vector<std::byte>& src; ///< Input buffer bytes.
    const std::vector<std::byte>& weight; ///< Per-head weight bytes.
    std::size_t numHeads; ///< Head count.
    std::size_t headDim; ///< Head dimension.
    float eps; ///< Stability epsilon.
};

/// @brief Arguments for single-token causal 1D convolution with SiLU (`COMP-003`, `COMP-005`).
/// @satisfies COMP-002-06
struct CausalConvArgs {
    std::vector<std::byte>& dst; ///< Output buffer bytes.
    std::vector<std::byte>& convState; ///< Rolling convolution state bytes.
    const std::vector<std::byte>& input; ///< Input vector bytes.
    const std::vector<std::byte>& weights; ///< Convolution kernel weights.
    std::size_t convDim; ///< Channel count.
    std::size_t kernelSize; ///< Kernel tap count.
};

/// @brief Arguments for batched causal 1D convolution with SiLU (`COMP-003`, `COMP-005`).
/// @satisfies COMP-002-06
struct CausalConvBatchArgs {
    std::vector<std::byte>& dst; ///< Output batch bytes.
    std::vector<std::byte>& convState; ///< Rolling convolution state bytes.
    const std::vector<std::byte>& input; ///< Input batch bytes.
    const std::vector<std::byte>& weights; ///< Convolution kernel weights.
    std::size_t convDim; ///< Channel count.
    std::size_t kernelSize; ///< Kernel tap count.
    std::size_t batch; ///< Token batch size.
    std::size_t inputStride { 0 }; ///< Optional source row stride in floats (`0` = `convDim`).
    std::size_t inputOffset { 0 }; ///< Optional source column offset in floats.
};

/// @brief Arguments for batched causal 1D convolution with snapshots (`COMP-003`, `COMP-005`).
/// @satisfies COMP-002-06
struct CausalConvSnapArgs {
    std::vector<std::byte>& dst; ///< Output batch bytes.
    std::vector<std::byte>& convState; ///< Rolling convolution state bytes.
    std::span<std::vector<std::byte>* const> snaps; ///< Per-step snapshot destination buffers.
    const std::vector<std::byte>& input; ///< Input batch bytes.
    const std::vector<std::byte>& weights; ///< Convolution kernel weights.
    std::size_t convDim; ///< Channel count.
    std::size_t kernelSize; ///< Kernel tap count.
    std::size_t batch; ///< Token batch size.
    std::size_t inputStride { 0 }; ///< Optional source row stride in floats (`0` = `convDim`).
    std::size_t inputOffset { 0 }; ///< Optional source column offset in floats.
};

/// @brief Arguments for DeltaNet query-key-value and gate preparation (`COMP-003`, `COMP-005`).
/// @satisfies COMP-002-06
struct DeltaNetPrepareArgs {
    std::vector<std::byte>& qOut; ///< Output normalised queries.
    std::vector<std::byte>& kOut; ///< Output normalised keys.
    std::vector<std::byte>& vOut; ///< Output values.
    std::vector<std::byte>& decayOut; ///< Output decay scalars.
    std::vector<std::byte>& betaOut; ///< Output beta scalars.
    const std::vector<std::byte>& convQkv; ///< Convolved query-key-value input bytes.
    const std::vector<std::byte>& alphaRaw; ///< Raw alpha gate bytes.
    const std::vector<std::byte>& betaRaw; ///< Raw beta gate bytes.
    const std::vector<std::byte>& dtBias; ///< Time-step bias bytes.
    const std::vector<std::byte>& ssmA; ///< State-space A parameter bytes.
    std::size_t numKHeads; ///< Key head count.
    std::size_t numVHeads; ///< Value head count.
    std::size_t stateDim; ///< State dimension per head.
    float eps; ///< Normalisation stability epsilon.
    std::size_t alphaOffsetOrBatch; ///< Alpha offset (single) or batch size (batched).
    std::size_t betaAlphaStride { 0 }; ///< Optional source row stride in floats (`0` = `numVHeads`).
    std::size_t alphaOffset { 0 }; ///< Optional column offset for `alphaRaw`.
    std::size_t betaOffset { 0 }; ///< Optional column offset for `betaRaw`.
};

/// @brief Arguments for single-token Gated DeltaNet recurrence (`COMP-003`, `COMP-005`).
/// @satisfies COMP-002-06
struct DeltaNetStepArgs {
    std::vector<std::byte>& out; ///< Output vector bytes.
    std::vector<std::byte>& stateBuf; ///< Recurrent state buffer bytes.
    const std::vector<std::byte>& q; ///< Query vector bytes.
    const std::vector<std::byte>& k; ///< Key vector bytes.
    const std::vector<std::byte>& v; ///< Value vector bytes.
    const std::vector<std::byte>& decay; ///< Decay vector bytes.
    const std::vector<std::byte>& beta; ///< Beta vector bytes.
    std::size_t numHeads; ///< Head count.
    std::size_t headDim; ///< Head dimension.
};

/// @brief Arguments for batched Gated DeltaNet recurrence (`COMP-003`, `COMP-005`).
/// @satisfies COMP-002-06
struct DeltaNetBatchArgs {
    std::vector<std::byte>& out; ///< Output batch bytes.
    std::vector<std::byte>& stateBuf; ///< Recurrent state buffer bytes.
    const std::vector<std::byte>& q; ///< Query batch bytes.
    const std::vector<std::byte>& k; ///< Key batch bytes.
    const std::vector<std::byte>& v; ///< Value batch bytes.
    const std::vector<std::byte>& decay; ///< Decay batch bytes.
    const std::vector<std::byte>& beta; ///< Beta batch bytes.
    std::size_t numHeads; ///< Head count.
    std::size_t headDim; ///< Head dimension.
    std::size_t batch; ///< Token batch size.
};

/// @brief Arguments for batched Gated DeltaNet recurrence with snapshots (`COMP-003`, `COMP-005`).
/// @satisfies COMP-002-06
struct DeltaNetSnapArgs {
    std::vector<std::byte>& out; ///< Output batch bytes.
    std::vector<std::byte>& stateBuf; ///< Recurrent state buffer bytes.
    std::span<std::vector<std::byte>* const> snaps; ///< Per-step snapshot destination buffers.
    const std::vector<std::byte>& q; ///< Query batch bytes.
    const std::vector<std::byte>& k; ///< Key batch bytes.
    const std::vector<std::byte>& v; ///< Value batch bytes.
    const std::vector<std::byte>& decay; ///< Decay batch bytes.
    const std::vector<std::byte>& beta; ///< Beta batch bytes.
    std::size_t numHeads; ///< Head count.
    std::size_t headDim; ///< Head dimension.
    std::size_t batch; ///< Token batch size.
};

/// @brief Arguments for gated RMS normalisation with SiLU (`COMP-003`, `COMP-005`).
/// @satisfies COMP-002-06
struct GatedRmsNormArgs {
    std::vector<std::byte>& dst; ///< Output buffer bytes.
    const std::vector<std::byte>& src; ///< Input buffer bytes.
    const std::vector<std::byte>& weight; ///< Scale weight bytes.
    const std::vector<std::byte>& gate; ///< Gate activation bytes.
    std::size_t numHeads; ///< Head count.
    std::size_t headDim; ///< Head dimension.
    float eps; ///< Stability epsilon.
};

/// @brief Arguments for fused residual add and RMS normalisation (`COMP-003`, `COMP-005`).
/// @satisfies COMP-002-06
struct AddRmsNormArgs {
    std::vector<std::byte>& residual; ///< In-place residual accumulation buffer.
    std::vector<std::byte>& normOut; ///< Normalised output bytes.
    const std::vector<std::byte>& delta; ///< Delta term bytes.
    const std::vector<std::byte>& weight; ///< Scale weight bytes.
    std::size_t count; ///< Vector length.
    float eps; ///< Stability epsilon.
};

/// @brief Arguments for batched fused residual add and RMS normalisation (`COMP-003`, `COMP-005`).
/// @satisfies COMP-002-07
struct AddRmsNormBatchArgs {
    std::vector<std::byte>& residual; ///< In-place residual accumulation batch.
    std::vector<std::byte>& normOut; ///< Normalised output batch bytes.
    const std::vector<std::byte>& delta; ///< Delta batch bytes.
    const std::vector<std::byte>& weight; ///< Scale weight bytes.
    std::size_t count; ///< Vector length per row.
    float eps; ///< Stability epsilon.
    std::size_t batch; ///< Batch row count.
};

} // namespace generic
