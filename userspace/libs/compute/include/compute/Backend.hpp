#pragma once

#include "compute/BackendOps.hpp"
#include "compute/BackendParams.hpp"
#include "compute/BackendTypes.hpp"

namespace compute {

/// @brief Abstract pluggable compute-backend HAL for Qwen3.5-4B inference (`REQ-008`, `REQ-009`).
///          transformer layers: buffer management, `add`, `rmsNorm`, `siluMul`, `softmax`, `rope`,
///          `matVecF32`, `matVecQ4K`, `matVecQ6K`, `gatedDeltaNetStep`, and `gqaAttention`.
/// @satisfies COMP-001-01
class Backend : public BackendOps {
public:
    /// @brief Virtual destructor releasing backend resources.
    ~Backend() noexcept override = default;

    /// @brief Default constructor for derived backends.
    Backend() noexcept = default;
    /// @brief Deleted copy constructor.
    Backend(const Backend&) = delete;
    /// @brief Deleted copy assignment operator.
    Backend& operator=(const Backend&) = delete;
    /// @brief Deleted move constructor.
    Backend(Backend&&) = delete;
    /// @brief Deleted move assignment operator.
    Backend& operator=(Backend&&) = delete;

    /// @brief Returns metadata describing this backend and active device.
    /// @return Const reference to `BackendInfo`.
    [[nodiscard]] virtual const BackendInfo& info() const noexcept = 0;

    /// @brief Returns total device global memory in bytes (`0` when unknown or host-only, `REQ-008`, `REQ-019`).
    /// @return Device global memory capacity in bytes.
    [[nodiscard]] virtual std::size_t deviceGlobalMemBytes() const noexcept
    {
        return 0;
    }

    /// @brief Returns free-VRAM and upstream PCIe topology information for this device (`REQ-008`, `COMP-001`).
    /// @return Populated `DeviceTopologyInfo` structure.
    [[nodiscard]] virtual DeviceTopologyInfo deviceTopology() const noexcept
    {
        DeviceTopologyInfo info;
        info.totalMemBytes = deviceGlobalMemBytes();
        return info;
    }

    /// @brief Allocates a device/host buffer of `byteSize` bytes (`COMP-001`).
    /// @param byteSize Buffer size in bytes.
    /// @return Allocated `BufferId`, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<BufferId, ErrorCode> allocate(std::size_t byteSize) = 0;

    /// @brief Allocates a buffer in the requested `MemoryTier` (`REQ-008`, `REQ-019`, `COMP-001`).
    /// @param byteSize Buffer size in bytes.
    /// @param tier Target memory tier.
    /// @param readOnly True when the device accesses this buffer read-only.
    /// @return Allocated `BufferId`, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<BufferId, ErrorCode> allocateTiered(
        std::size_t byteSize, MemoryTier tier, bool readOnly = false)
    {
        (void)tier;
        (void)readOnly;
        return allocate(byteSize);
    }

    /// @brief Releases a previously allocated buffer (`COMP-001`).
    /// @param id Buffer handle to release.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    // misra-cpp23-exempt: MISRA-M23-004 (std-expected) - virtual buffer free method returns std::expected
    [[nodiscard]] virtual std::expected<void, ErrorCode> free(BufferId id) noexcept = 0;

    /// @brief Returns the allocated byte length of `id`.
    /// @param id Buffer handle.
    /// @return Buffer size in bytes, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<std::size_t, ErrorCode> bufferSize(BufferId id) const noexcept = 0;

    /// @brief Enqueues an async copy on the secondary transfer queue (`REQ-008`, `OCL-003`).
    /// @details Defaults to synchronous `copyBuffer` returning `invalidFenceId`.
    /// @param params Transfer queue copy parameters.
    /// @return Fence handle tracking copy completion, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<FenceId, ErrorCode> copyBufferAsyncOnTransferQueue(
        const CopyBufferAsyncOnTransferQueueParams& params) noexcept
    {
        (void)params.waitComputeFence;
        const std::expected<void, ErrorCode> ok
            = copyBuffer(params.dst, params.src, params.byteSize, params.dstOffset, params.srcOffset);
        if (!ok) {
            return std::unexpected(ok.error());
        }
        return invalidFenceId;
    }

    /// @brief Inserts a compute-queue dependency on `transferFence` without stalling the host (`REQ-008`, `OCL-003`).
    /// @param transferFence Fence handle returned by a transfer operation.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> enqueueComputeWait(FenceId transferFence) noexcept
    {
        (void)transferFence;
        return {};
    }

    /// @brief Records a fence on the compute queue after all previously enqueued kernels (`REQ-008`, `OCL-003`).
    /// @return Fence handle for the recorded compute point, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<FenceId, ErrorCode> recordComputeFence() noexcept
    {
        return invalidFenceId;
    }

    /// @brief Blocks the host until `fence` completes (`REQ-008`, `OCL-003`).
    /// @param fence Fence handle to wait on.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> waitFence(FenceId fence) noexcept
    {
        (void)fence;
        return {};
    }

    /// @brief Releases a fence handle previously returned by `recordComputeFence` or transfer calls (`OCL-003`).
    /// @param fence Fence handle to release.
    virtual void releaseFence(FenceId fence) noexcept
    {
        (void)fence;
    }

    /// @brief Copies host bytes into `dst` starting at `dstOffset` (`COMP-001`).
    /// @param dst Destination device buffer handle.
    /// @param src Host byte span to upload.
    /// @param dstOffset Byte offset into `dst`.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> upload(
        BufferId dst, std::span<const std::byte> src, std::size_t dstOffset = 0) noexcept = 0;

    /// @brief Upload bytes at offset zero and allow immediate reuse of the source.
    /// @details `COMP-001-18` orders subsequent compute work after the upload. The default implementation completes the
    /// copy synchronously.
    /// @param[in] dst Destination buffer.
    /// @param[in] src Bytes available only for the duration of this call.
    /// @return Success on submission or the first upload error.
    /// @throws None (noexcept).
    /// @satisfies COMP-001-18
    [[nodiscard]] virtual std::expected<void, ErrorCode> uploadStaged(
        BufferId dst, std::span<const std::byte> src) noexcept
    {
        return upload(dst, src);
    }

    /// @brief Enqueues a non-blocking host-to-device upload for small persistent buffers (`REQ-008`, `COMP-001`).
    /// @details Defaults to synchronous `upload` on backends without asynchronous write support.
    /// @param dst Destination device buffer handle.
    /// @param src Host byte span remaining valid until the queue drains.
    /// @param dstOffset Byte offset into `dst`.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> uploadAsync(
        BufferId dst, std::span<const std::byte> src, std::size_t dstOffset = 0) noexcept
    {
        return upload(dst, src, dstOffset);
    }

    /// @brief Copies bytes from `src` starting at `srcOffset` into host span `dst` (`COMP-001`).
    /// @param src Source device buffer handle.
    /// @param dst Host byte span receiving downloaded bytes.
    /// @param srcOffset Byte offset into `src`.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> download(
        BufferId src, std::span<std::byte> dst, std::size_t srcOffset = 0) const noexcept = 0;

    /// @brief Element-wise addition: `dst[i] = a[i] + b[i]` (`COMP-003`).
    /// @param dst Output float buffer handle.
    /// @param a First input float buffer handle.
    /// @param b Second input float buffer handle.
    /// @param count Number of float elements.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> add(
        BufferId dst, BufferId a, BufferId b, std::size_t count) noexcept = 0;

    /// @brief Root Mean Square Layer Normalisation: `dst[i] = x[i] / rms(x) * weight[i]` (`COMP-003`).
    /// @param dst Output normalised float buffer handle.
    /// @param x Input float buffer handle.
    /// @param weight Per-element scale weight buffer handle.
    /// @param count Number of float elements.
    /// @param eps Small positive constant for numerical stability.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> rmsNorm(
        BufferId dst, BufferId x, BufferId weight, std::size_t count, float eps) noexcept = 0;

    /// @brief Fused SwiGLU activation: `dst[i] = silu(gate[i]) * up[i]` (`COMP-003`).
    /// @param dst Output float buffer handle.
    /// @param gate Gate input float buffer handle.
    /// @param up Up-projection input float buffer handle.
    /// @param count Number of float elements.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> siluMul(
        BufferId dst, BufferId gate, BufferId up, std::size_t count) noexcept = 0;

    /// @brief Numerically stable softmax over `count` floats (`COMP-003`).
    /// @param dst Output probability float buffer handle.
    /// @param x Input logit float buffer handle.
    /// @param count Number of float elements.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> softmax(BufferId dst, BufferId x, std::size_t count) noexcept
        = 0;

    /// @brief Applies half-split (NeoX) Rotary Positional Embedding across heads (`COMP-003`).
    /// @details Passing `rotaryDim == 0` rotates the entire `headDim`.
    /// @param params Single-token RoPE parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> rope(const RopeParams& params) noexcept = 0;

    /// @brief Computes matrix-vector product with native IEEE 754 binary16 weights (`REQ-008`, `REQ-019`, `COMP-002`).
    /// @param dst Output float buffer handle.
    /// @param f16Weights Row-major binary16 weight matrix buffer handle.
    /// @param vec Input float vector buffer handle.
    /// @param rows Number of matrix rows.
    /// @param cols Number of matrix columns.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> matVecF16(
        BufferId dst, BufferId f16Weights, BufferId vec, std::size_t rows, std::size_t cols) noexcept
    {
        (void)dst;
        (void)f16Weights;
        (void)vec;
        (void)rows;
        (void)cols;
        return std::unexpected(ErrorCode::NotSupported);
    }

    /// @brief Computes batched matrix multiplication with native IEEE 754 binary16 weights (`REQ-008`, `REQ-019`,
    /// `COMP-002`).
    /// @param params Batched matrix multiplication parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> matMatF16(const MatMatParams& params) noexcept
    {
        (void)params;
        return std::unexpected(ErrorCode::NotSupported);
    }

    /// @brief Computes exact Qwen4 Layer-1 PLE per-stream RMSNorm and inner-product sigmoid gate (`REQ-019`,
    /// `COMP-003`).
    /// @param params PLE normalisation and gating parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> pleNormGate(const PleNormGateParams& params) noexcept
    {
        (void)params;
        return std::unexpected(ErrorCode::NotSupported);
    }

    /// @brief Applies exact Qwen4 Layer-1 PLE circular dilated depthwise conv1d and SiLU add into `resHc` (`REQ-019`,
    /// `COMP-003`).
    /// @param params PLE circular convolution parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> pleCircularConv1dAdd(
        const PleCircularConv1dAddParams& params) noexcept
    {
        (void)params;
        return std::unexpected(ErrorCode::NotSupported);
    }

    /// @brief Computes fused `hc_*_up` projection and `hcCombineStreams` in one pass (`REQ-008`, `REQ-019`,
    /// `COMP-003`).
    /// @param params Fused up-projection and stream-combination parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> hcUpCombine(const HcUpCombineParams& params) noexcept
    {
        (void)params;
        return std::unexpected(ErrorCode::NotSupported);
    }

    /// @brief Computes fused `hcActivateLo`, `Q8_0` `hc_*_up` projection, and `hcCombineStreams` (`REQ-008`,
    /// `REQ-019`, `COMP-003`).
    /// @param params Fused Q8_0 up-projection and stream-combination parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> hcUpCombineQ80(const HcUpCombineQ80Params& params) noexcept
    {
        (void)params;
        return std::unexpected(ErrorCode::NotSupported);
    }

    /// @brief Computes unweighted mean across `hcCount` Hyper-Connection streams (`REQ-021`, `COMP-003`).
    /// @param dst Output float buffer handle.
    /// @param resHc Input Hyper-Connection residual stream buffer handle.
    /// @param hcCount Number of Hyper-Connection streams.
    /// @param hiddenDim Hidden vector dimension per stream.
    /// @param batch Number of tokens in the batch.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> hcStreamMean(
        BufferId dst, BufferId resHc, std::size_t hcCount, std::size_t hiddenDim, std::size_t batch) noexcept
    {
        (void)dst;
        (void)resHc;
        (void)hcCount;
        (void)hiddenDim;
        (void)batch;
        return std::unexpected(ErrorCode::NotSupported);
    }

    /// @brief Computes unweighted mean across `hcCount` Hyper-Connection streams into a strided slice (`REQ-021`,
    /// `COMP-003`).
    /// @param params Strided stream-mean parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> hcStreamMeanStrided(
        const HcStreamMeanStridedParams& params) noexcept
    {
        (void)params;
        return std::unexpected(ErrorCode::NotSupported);
    }

    /// @brief Applies DFlash2 grouped dynamic causal convolution (`REQ-021`, `COMP-003`).
    /// @param params Dynamic causal convolution parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> dflash2DynamicConv(
        const Dflash2DynamicConvParams& params) noexcept
    {
        (void)params;
        return std::unexpected(ErrorCode::NotSupported);
    }

    /// @brief Matrix-vector multiply over row-major FP32 weights: `dst[r] = sum_c W[r, c] * vec[c]` (`COMP-002`).
    /// @param dst Output float buffer handle.
    /// @param weights Row-major FP32 weight matrix buffer handle.
    /// @param vec Input float vector buffer handle.
    /// @param rows Number of matrix rows.
    /// @param cols Number of matrix columns.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> matVecF32(
        BufferId dst, BufferId weights, BufferId vec, std::size_t rows, std::size_t cols) noexcept = 0;

    /// @brief Matrix-vector multiply over `Q4_K` super-block weights (`REQ-009`, `COMP-002`).
    /// @param dst Output float buffer handle.
    /// @param q4kWeights Quantised Q4_K weight matrix buffer handle.
    /// @param vec Input float vector buffer handle.
    /// @param rows Number of matrix rows.
    /// @param cols Number of matrix columns.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> matVecQ4K(
        BufferId dst, BufferId q4kWeights, BufferId vec, std::size_t rows, std::size_t cols) noexcept = 0;

    /// @brief Matrix-vector multiply over `Q5_K` super-block weights (`REQ-009`, `COMP-002`).
    /// @param dst Output float buffer handle.
    /// @param q5kWeights Quantised Q5_K weight matrix buffer handle.
    /// @param vec Input float vector buffer handle.
    /// @param rows Number of matrix rows.
    /// @param cols Number of matrix columns.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> matVecQ5K(
        BufferId dst, BufferId q5kWeights, BufferId vec, std::size_t rows, std::size_t cols) noexcept = 0;

    /// @brief Matrix-vector multiply over `Q6_K` super-block weights (`REQ-009`, `COMP-002`).
    /// @param dst Output float buffer handle.
    /// @param q6kWeights Quantised Q6_K weight matrix buffer handle.
    /// @param vec Input float vector buffer handle.
    /// @param rows Number of matrix rows.
    /// @param cols Number of matrix columns.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> matVecQ6K(
        BufferId dst, BufferId q6kWeights, BufferId vec, std::size_t rows, std::size_t cols) noexcept = 0;

    /// @brief Matrix-vector multiply over `IQ4_XS` non-linear super-block weights (`REQ-019`, `COMP-002`).
    /// @param dst Output float buffer handle.
    /// @param iq4xsWeights Quantised IQ4_XS weight matrix buffer handle.
    /// @param vec Input float vector buffer handle.
    /// @param rows Number of matrix rows.
    /// @param cols Number of matrix columns (multiple of 256).
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> matVecIQ4XS(
        BufferId dst, BufferId iq4xsWeights, BufferId vec, std::size_t rows, std::size_t cols) noexcept
    {
        (void)dst;
        (void)iq4xsWeights;
        (void)vec;
        (void)rows;
        (void)cols;
        return std::unexpected(ErrorCode::NotSupported);
    }

    /// @brief Batched `IQ4_XS` matrix multiply (`REQ-019`, `COMP-002`).
    /// @param params Batched matrix multiplication parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> matMatIQ4XS(const MatMatParams& params) noexcept
    {
        (void)params;
        return std::unexpected(ErrorCode::NotSupported);
    }

    /// @brief Single recurrent step of Gated DeltaNet linear attention (`REQ-009`, `COMP-003`).
    /// @param params Single-step Gated DeltaNet parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> gatedDeltaNetStep(
        const GatedDeltaNetStepParams& params) noexcept = 0;

    /// @brief Single-query Grouped Query Attention over a cached KV sequence (`REQ-009`, `COMP-003`).
    /// @param params Single-token GQA attention parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> gqaAttention(const GqaAttentionParams& params) = 0;

    /// @brief Applies RMSNorm independently to each head using a shared per-head weight (`REQ-009`, `COMP-003`).
    /// @param params Per-head RMS normalisation parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> headRmsNorm(const HeadRmsNormParams& params) noexcept = 0;

    /// @brief Element-wise sigmoid-gated multiply: `dst[i] = a[i] * sigmoid(gate[i])` (`REQ-009`, `COMP-003`).
    /// @param dst Output float buffer handle.
    /// @param a Input float buffer handle.
    /// @param gate Gate input float buffer handle.
    /// @param count Number of float elements.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> sigmoidMul(
        BufferId dst, BufferId a, BufferId gate, std::size_t count) noexcept = 0;

    /// @brief Fused per-head RMSNorm and sigmoid output gating (`REQ-008`, `REQ-019`, `COMP-003`).
    /// @param params Fused per-head RMSNorm and sigmoid-multiply parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> headRmsNormSigmoidMul(
        const HeadRmsNormSigmoidMulParams& params) noexcept
    {
        if (params.gateOffset != 0) {
            return std::unexpected(ErrorCode::NotSupported);
        }
        const std::expected<void, ErrorCode> ok
            = headRmsNorm({ params.dst, params.src, params.weight, params.numHeads, params.headDim, params.eps });
        if (!ok) {
            return ok;
        }
        return sigmoidMul(params.dst, params.dst, params.gate, params.numHeads * params.headDim);
    }

    /// @brief Copies one token's K and V vectors into the KV cache (`REQ-009`, `COMP-003`).
    /// @param params Single-token KV cache append parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> kvCacheAppend(const KvCacheAppendParams& params) noexcept = 0;

    /// @brief Shifts causal 1D convolution state, applies depthwise weights, and activates with SiLU (`REQ-009`,
    /// `COMP-003`).
    /// @param params Single-step causal convolution parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> causalConv1dSilu(const CausalConv1dSiluParams& params) noexcept
        = 0;

    /// @brief Prepares L2-normalised, tiled Q/K/V and scalar decay/beta for Gated DeltaNet (`REQ-009`, `COMP-003`).
    /// @param params Gated DeltaNet preparation parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> deltaNetPrepare(const DeltaNetPrepareParams& params) noexcept
        = 0;

    /// @brief Applies per-head RMSNorm multiplied by `silu(gate)` (`REQ-009`, `COMP-003`).
    /// @param params Gated RMS normalisation parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> gatedRmsNormSilu(const GatedRmsNormSiluParams& params) noexcept
        = 0;

    /// @brief Fused in-place residual add and RMSNorm (`REQ-009`, `COMP-003`).
    /// @param params Single-token fused add and RMSNorm parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> addRmsNorm(const AddRmsNormParams& params) noexcept = 0;

    /// @brief Fused SwiGLU MLP projection over `Q4_K` gate and up weights (`REQ-009`, `COMP-002`, `COMP-003`).
    /// @param params Fused SwiGLU projection parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> fusedSwiGluQ4K(const FusedSwiGluParams& params) noexcept = 0;

    /// @brief Fused `Q5_K` gate+up+SiLU*mul MLP step sharing activation loads (`REQ-008`, `REQ-019`, `COMP-002`).
    /// @param params Fused SwiGLU projection parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> fusedSwiGluQ5K(const FusedSwiGluParams& params) noexcept
    {
        (void)params;
        return std::unexpected(ErrorCode::NotSupported);
    }

    /// @brief Fused `Q6_K` gate+up+SiLU*mul MLP step sharing activation loads (`REQ-008`, `REQ-019`, `COMP-002`).
    /// @param params Fused SwiGLU projection parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> fusedSwiGluQ6K(const FusedSwiGluParams& params) noexcept
    {
        (void)params;
        return std::unexpected(ErrorCode::NotSupported);
    }

    /// @brief Fused `Q8_0` gate+up+SiLU*mul MLP step sharing activation loads (`REQ-008`, `REQ-019`, `COMP-002`).
    /// @param params Fused SwiGLU projection parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> fusedSwiGluQ80(const FusedSwiGluParams& params) noexcept
    {
        (void)params;
        return std::unexpected(ErrorCode::NotSupported);
    }

    /// @brief Copies one row of an FP32 embedding table on-device (`REQ-009`, `COMP-002`).
    /// @param dst Output float buffer handle.
    /// @param weights FP32 embedding table buffer handle.
    /// @param tokenId Zero-based token row index.
    /// @param vocabSize Total number of rows in the embedding table.
    /// @param cols Embedding dimension.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> embeddingLookupF32(
        BufferId dst, BufferId weights, std::size_t tokenId, std::size_t vocabSize, std::size_t cols) noexcept = 0;

    /// @brief Dequantises one row of a `Q4_K` embedding table on-device (`REQ-009`, `COMP-002`).
    /// @param dst Output float buffer handle.
    /// @param q4kWeights Quantised Q4_K embedding table buffer handle.
    /// @param tokenId Zero-based token row index.
    /// @param vocabSize Total number of rows in the embedding table.
    /// @param cols Embedding dimension.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> embeddingLookupQ4K(
        BufferId dst, BufferId q4kWeights, std::size_t tokenId, std::size_t vocabSize, std::size_t cols) noexcept = 0;

    /// @brief Dequantises one row of a `Q5_K` embedding table on-device (`REQ-009`, `COMP-002`).
    /// @param dst Output float buffer handle.
    /// @param q5kWeights Quantised Q5_K embedding table buffer handle.
    /// @param tokenId Zero-based token row index.
    /// @param vocabSize Total number of rows in the embedding table.
    /// @param cols Embedding dimension.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> embeddingLookupQ5K(
        BufferId dst, BufferId q5kWeights, std::size_t tokenId, std::size_t vocabSize, std::size_t cols) noexcept = 0;

    /// @brief Dequantises one row of a `Q6_K` embedding table on-device (`REQ-009`, `COMP-002`).
    /// @param dst Output float buffer handle.
    /// @param q6kWeights Quantised Q6_K embedding table buffer handle.
    /// @param tokenId Zero-based token row index.
    /// @param vocabSize Total number of rows in the embedding table.
    /// @param cols Embedding dimension.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> embeddingLookupQ6K(
        BufferId dst, BufferId q6kWeights, std::size_t tokenId, std::size_t vocabSize, std::size_t cols) noexcept = 0;

    /// @brief Computes the maximum value and smallest maximising index of `x` (`REQ-009`, `COMP-003`).
    /// @param outVal Output single-float buffer receiving the maximum value.
    /// @param outIdx Output single-uint32 buffer receiving the argmax index.
    /// @param x Input float buffer handle.
    /// @param count Number of float elements.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> argmax(
        BufferId outVal, BufferId outIdx, BufferId x, std::size_t count) noexcept = 0;

    /// @brief Collects logit entries at or above `maxValBuf[0] - margin` (`REQ-009`, `COMP-003`).
    /// @param params Logit filtering parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> filterLogitsAbove(
        const FilterLogitsAboveParams& params) noexcept = 0;

    /// @brief Applies repetition and presence penalties in-place to logits (`REQ-009`, `REQ-019`, `COMP-003`).
    /// @param params Token penalty parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> applyTokenPenalties(
        const ApplyTokenPenaltiesParams& params) noexcept = 0;

    /// @brief Selects the exact top-`k` `(value, index)` pairs in descending order (`REQ-009`, `REQ-019`, `COMP-003`).
    /// @param outVals Output float buffer receiving the top-`k` values.
    /// @param outIds Output uint32 buffer receiving the top-`k` indices.
    /// @param x Input float buffer handle.
    /// @param count Number of float elements in `x`.
    /// @param k Number of top entries to select (`1 <= k <= 256`).
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> topKSelect(
        BufferId outVals, BufferId outIds, BufferId x, std::size_t count, std::size_t k) noexcept = 0;

    /// @brief Computes deterministic per-row argmax across a contiguous logit batch (`REQ-009`, `REQ-021`, `COMP-003`).
    /// @param params Batched argmax parameters.
    /// @return Empty expected on success, or `ErrorCode::NotSupported` when unimplemented.
    [[nodiscard]] virtual std::expected<void, ErrorCode> argmaxBatch(const ArgmaxBatchParams& params) noexcept
    {
        (void)params;
        return std::unexpected(ErrorCode::NotSupported);
    }

    /// @brief Selects exact descending top-`k` pairs per row across a logit batch (`REQ-009`, `REQ-021`, `COMP-003`).
    /// @param params Batched top-K selection parameters.
    /// @return Empty expected on success, or `ErrorCode::NotSupported` when unimplemented.
    [[nodiscard]] virtual std::expected<void, ErrorCode> topKSelectBatch(const TopKSelectBatchParams& params) noexcept
    {
        (void)params;
        return std::unexpected(ErrorCode::NotSupported);
    }

    /// @brief Copies `count` floats from `src[srcOffsetElems..)` to `dst[0..count)` (`REQ-009`, `COMP-001`).
    /// @param dst Output float buffer handle.
    /// @param src Source float buffer handle.
    /// @param srcOffsetElems Starting float element index in `src`.
    /// @param count Number of float elements to copy.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> copyFloatSlice(
        BufferId dst, BufferId src, std::size_t srcOffsetElems, std::size_t count) noexcept = 0;

    /// @brief Batched FP32 matrix multiply: `dst[t, r] = sum_c weights[r, c] * mat[t, c]` (`REQ-009`, `COMP-002`).
    /// @param params Batched matrix multiplication parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> matMatF32(const MatMatParams& params) noexcept = 0;

    /// @brief Batched `Q4_K` matrix multiply (`REQ-009`, `COMP-002`).
    /// @param params Batched matrix multiplication parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> matMatQ4K(const MatMatParams& params) noexcept = 0;

    /// @brief Batched `Q5_K` matrix multiply (`REQ-009`, `COMP-002`).
    /// @param params Batched matrix multiplication parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> matMatQ5K(const MatMatParams& params) noexcept = 0;

    /// @brief Batched `Q6_K` matrix multiply (`REQ-009`, `COMP-002`).
    /// @param params Batched matrix multiplication parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> matMatQ6K(const MatMatParams& params) noexcept = 0;

    /// @brief Batched FP32 embedding lookup on-device (`REQ-009`, `COMP-002`).
    /// @param params Batched embedding lookup parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> embeddingLookupBatchF32(
        const EmbeddingBatchParams& params) noexcept = 0;

    /// @brief Batched `Q4_K` embedding lookup on-device (`REQ-009`, `COMP-002`).
    /// @param params Batched embedding lookup parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> embeddingLookupBatchQ4K(
        const EmbeddingBatchParams& params) noexcept = 0;

    /// @brief Batched `Q5_K` embedding lookup on-device (`REQ-009`, `COMP-002`).
    /// @param params Batched embedding lookup parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> embeddingLookupBatchQ5K(
        const EmbeddingBatchParams& params) noexcept = 0;

    /// @brief Batched `Q6_K` embedding lookup on-device (`REQ-009`, `COMP-002`).
    /// @param params Batched embedding lookup parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> embeddingLookupBatchQ6K(
        const EmbeddingBatchParams& params) noexcept = 0;

    /// @brief Batched RMSNorm applied independently to each token row (`REQ-009`, `COMP-003`).
    /// @param params Batched RMS normalisation parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> rmsNormBatch(const RmsNormBatchParams& params) noexcept = 0;

    /// @brief Batched fused residual add and RMSNorm across token rows (`REQ-009`, `COMP-003`).
    /// @param params Batched fused add and RMSNorm parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> addRmsNormBatch(const AddRmsNormBatchParams& params) noexcept
        = 0;

    /// @brief Batched partial half-split NeoX RoPE (`REQ-009`, `COMP-003`).
    /// @param params Batched RoPE parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> ropeBatch(const RopeBatchParams& params) noexcept = 0;

    /// @brief Appends consecutive K/V token rows into the KV cache (`REQ-009`, `COMP-003`).
    /// @param params Batched KV cache append parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> kvCacheAppendBatch(
        const KvCacheAppendBatchParams& params) noexcept = 0;

    /// @brief Applies causal depthwise 1D convolution and SiLU sequentially over a batch (`REQ-009`, `COMP-003`).
    /// @param params Batched causal convolution parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> causalConv1dSiluBatch(
        const CausalConv1dSiluBatchParams& params) noexcept = 0;

    /// @brief Prepares L2-normalised Q/K/V, decay, and beta for a batch of tokens (`REQ-009`, `COMP-003`).
    /// @param params Batched Gated DeltaNet preparation parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> deltaNetPrepareBatch(
        const DeltaNetPrepareBatchParams& params) noexcept = 0;

    /// @brief Runs sequential recurrent Gated DeltaNet steps in one dispatch (`REQ-009`, `COMP-003`).
    /// @param params Batched Gated DeltaNet parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> gatedDeltaNetBatch(
        const GatedDeltaNetBatchParams& params) noexcept = 0;

    /// @brief Copies `byteSize` bytes device-to-device from `src` to `dst` (`REQ-009`, `COMP-001`).
    /// @param dst Destination device buffer handle.
    /// @param src Source device buffer handle.
    /// @param byteSize Number of bytes to copy.
    /// @param dstOffset Byte offset into `dst`.
    /// @param srcOffset Byte offset into `src`.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> copyBuffer(BufferId dst, BufferId src, std::size_t byteSize,
        std::size_t dstOffset = 0, std::size_t srcOffset = 0) noexcept = 0;

    /// @brief Matrix-vector product over `Q8_0` quantised weights (`REQ-009`, `COMP-002`).
    /// @param dst Output float buffer handle.
    /// @param q80Weights Quantised Q8_0 weight matrix buffer handle.
    /// @param vec Input float vector buffer handle.
    /// @param rows Number of matrix rows.
    /// @param cols Number of matrix columns.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> matVecQ80(
        BufferId dst, BufferId q80Weights, BufferId vec, std::size_t rows, std::size_t cols) noexcept = 0;

    /// @brief Batched `Q8_0` matrix multiply (`REQ-009`, `COMP-002`).
    /// @param params Batched matrix multiplication parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> matMatQ80(const MatMatParams& params) noexcept = 0;

    /// @brief Applies causal depthwise 1D convolution and SiLU over a batch and saves snapshots (`REQ-009`,
    /// `COMP-003`).
    /// @param params Batched causal convolution snapshot parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> causalConv1dSiluBatchSnap(
        const CausalConv1dSiluBatchSnapParams& params) noexcept = 0;

    /// @brief Runs sequential Gated DeltaNet steps and saves state snapshots (`REQ-009`, `COMP-003`).
    /// @param params Batched Gated DeltaNet snapshot parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> gatedDeltaNetBatchSnap(
        const GatedDeltaNetBatchSnapParams& params) noexcept = 0;

    /// @brief Causal batched Grouped Query Attention for a batch of tokens (`REQ-009`, `COMP-003`).
    /// @param params Batched GQA attention parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> gqaAttentionBatch(const GqaAttentionBatchParams& params) = 0;

    /// @brief Copies a contiguous slice from each row of a token-major matrix (`REQ-008`, `REQ-019`).
    /// @param params Batched float slice copy parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> copyFloatSliceBatch(
        const CopyFloatSliceBatchParams& params) noexcept = 0;

    /// @brief Computes grouped RMSNorm over independent vectors (`REQ-019`).
    /// @param params Grouped RMS normalisation parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> groupedRmsNorm(const GroupedRmsNormParams& params) noexcept
        = 0;

    /// @brief Applies in-place Hyper-Connection bottleneck activation (`REQ-019`).
    /// @param loInject In-place bottleneck and inject logit buffer handle.
    /// @param loDim Bottleneck activation dimension.
    /// @param hcCount Number of Hyper-Connection streams.
    /// @param batch Number of tokens in the batch.
    /// @param loOnlyDst Optional destination buffer for packed activated slices.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> hcActivateLo(BufferId loInject, std::size_t loDim,
        std::size_t hcCount, std::size_t batch = 1, BufferId loOnlyDst = invalidBufferId) noexcept = 0;

    /// @brief Combines gated Hyper-Connection streams into hidden vectors (`REQ-019`).
    /// @param params Hyper-Connection stream combination parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> hcCombineStreams(const HcCombineStreamsParams& params) noexcept
        = 0;

    /// @brief Injects sublayer outputs back into Hyper-Connection residual streams (`REQ-019`).
    /// @param params Hyper-Connection residual injection parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> hcResidualInject(const HcResidualInjectParams& params) noexcept
        = 0;

    /// @brief Injects sublayer outputs into residual streams and computes grouped RMSNorm (`REQ-008`, `REQ-019`,
    /// `COMP-003`).
    /// @param params Fused residual injection and normalisation parameters.
    /// @return Empty expected on success, or `ErrorCode` on failure.
    [[nodiscard]] virtual std::expected<void, ErrorCode> hcResidualInjectAndNorm(
        const HcResidualInjectAndNormParams& params) noexcept = 0;

    /// @brief Zero-copy span-aware causal GQA attention with in-place query/key RMSNorm and RoPE (`COMP-003`).
    /// @param params Packed sequence spans, buffers, and RoPE/norm hyperparameters.
    /// @return Empty expected on success, or `ErrorCode::NotSupported` when unimplemented.
    [[nodiscard]] virtual std::expected<void, ErrorCode> packedCausalAttention(
        const PackedCausalAttnParams& params) noexcept
    {
        (void)params;
        return std::unexpected(ErrorCode::NotSupported);
    }

    /// @brief Softmax, top-K expert selection, and renormalisation for Sparse MoE routing (`REQ-019`).
};

} // namespace compute
