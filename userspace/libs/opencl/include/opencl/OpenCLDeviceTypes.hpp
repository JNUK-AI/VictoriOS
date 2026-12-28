#pragma once

#include "compute/Backend.hpp"
#include "opencl/Loader.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

/// @brief OpenCL device selection options and internal state descriptors.
namespace opencl {

/// @brief Internal OpenCL helper forward declarations.
namespace detail {
/// @brief Internal kernel table helper for `OpenCLBackend`.
struct KernelRegistry;
/// @brief Describes one required OpenCL buffer binding for batch validation.
struct BufferSpec;
} // namespace detail

/// @brief Runtime device selection options for `OpenCLBackend::create` (`REQ-008`, `OCL-001`, `OCL-005`).
/// @satisfies OCL-003-10
struct DeviceSelection {
    bool preferGpu { true }; ///< Prefer `CL_DEVICE_TYPE_GPU` before falling back to all devices.
    std::size_t deviceIndex { 0 }; ///< Index into the enumerated device list.
    std::string libraryPath {}; ///< Optional explicit `libOpenCL.so` path for `dlopen`.
    /// @brief Kernel hierarchy selection (`Auto` or `Generic`).
    compute::KernelProfile kernelProfile { compute::KernelProfile::Auto };
    std::string profileOverride {}; ///< Optional explicit profile (`"generic"`, `"amd/gfx1200"`).
};

/// @brief Non-polymorphic Rule-of-Zero base holding OpenCL device, kernel, and buffer slot state.
/// @satisfies OCL-003-10
class OpenCLDeviceState {
protected:
    friend struct detail::KernelRegistry;

    /// @brief Tracks a live `cl_mem` object together with its byte size and generation tag (`COMP-001`).
    /// @satisfies OCL-003-10
    struct BufferEntry {
        ClMem handle { nullptr }; ///< Underlying OpenCL memory handle (`nullptr` when slot is free).
        std::size_t byteSize { 0 }; ///< Allocated size in bytes.
        /// @brief Monotonic generation preventing stale-handle reuse (`NoDispatchAfterFreeInv`).
        std::uint32_t generation { 1 };
        bool isPinned { false }; ///< `true` when allocated via `CL_MEM_ALLOC_HOST_PTR` (`PinnedHostZeroCopy`).
    };

    /// @brief Packs a 32-bit slot index and 32-bit generation into a non-zero `compute::BufferId`.
    /// @param[in] slot Zero-based index into `m_buffers`.
    /// @param[in] gen Current slot generation tag (`>= 1`).
    /// @return Packed `compute::BufferId`.
    /// @throws None (noexcept).
    [[nodiscard]] static constexpr compute::BufferId packBufferId(std::uint32_t slot, std::uint32_t gen) noexcept
    {
        return compute::BufferId { (static_cast<std::uint64_t>(gen) << 32U) | static_cast<std::uint64_t>(slot) };
    }

    /// @brief Resolves a generation-tagged `BufferId` to a live `BufferEntry*` in `O(1)` time.
    /// @param[in] id Buffer handle to validate.
    /// @return Pointer to live `BufferEntry`, or `nullptr` when invalid or freed (`NoDispatchAfterFreeInv`).
    /// @throws None (noexcept).
    [[nodiscard]] BufferEntry* findBuffer(compute::BufferId id) noexcept
    {
        if (id == compute::invalidBufferId)
            return nullptr;
        const auto slot = static_cast<std::size_t>(id.value & 0xFFFFFFFFULL);
        const auto gen  = static_cast<std::uint32_t>(id.value >> 32U);
        if ((gen == 0) || (slot >= m_buffers.size()))
            return nullptr;
        BufferEntry& entry = m_buffers[slot];
        if (!(entry.handle != nullptr) || (entry.generation != gen))
            return nullptr;
        return &entry;
    }

    /// @brief Const overload of `findBuffer`.
    /// @param[in] id Buffer handle to validate.
    /// @return Const pointer to live `BufferEntry`, or `nullptr` when invalid or freed.
    /// @throws None (noexcept).
    [[nodiscard]] const BufferEntry* findBuffer(compute::BufferId id) const noexcept
    {
        if (id == compute::invalidBufferId)
            return nullptr;
        const auto slot = static_cast<std::size_t>(id.value & 0xFFFFFFFFULL);
        const auto gen  = static_cast<std::uint32_t>(id.value >> 32U);
        if ((gen == 0) || (slot >= m_buffers.size()))
            return nullptr;
        const BufferEntry& entry = m_buffers[slot];
        if (!(entry.handle != nullptr) || (entry.generation != gen))
            return nullptr;
        return &entry;
    }

    /// @brief Tracks a live `cl_event` handle together with a generation tag (`OCL-003`).
    /// @satisfies OCL-003-10
    struct FenceEntry {
        ClEvent event { nullptr }; ///< Underlying OpenCL event handle (`nullptr` when slot is free).
        std::uint32_t generation { 1 }; ///< Monotonic generation preventing stale-fence reuse.
    };

    /// @brief Packs a 32-bit slot index and 32-bit generation into a non-zero `compute::FenceId`.
    /// @param[in] slot Zero-based index into `m_fences`.
    /// @param[in] gen Current slot generation tag (`>= 1`).
    /// @return Packed `compute::FenceId`.
    /// @throws None (noexcept).
    [[nodiscard]] static constexpr compute::FenceId packFenceId(std::uint32_t slot, std::uint32_t gen) noexcept
    {
        return compute::FenceId { (static_cast<std::uint64_t>(gen) << 32U) | static_cast<std::uint64_t>(slot) };
    }

    /// @brief Resolves a generation-tagged `FenceId` to a live `FenceEntry*` in `O(1)` time.
    /// @param[in] id Fence handle to validate.
    /// @return Pointer to live `FenceEntry`, or `nullptr` when invalid or released.
    /// @throws None (noexcept).
    [[nodiscard]] FenceEntry* findFence(compute::FenceId id) noexcept
    {
        if (id == compute::invalidFenceId)
            return nullptr;
        const auto slot = static_cast<std::size_t>(id.value & 0xFFFFFFFFULL);
        const auto gen  = static_cast<std::uint32_t>(id.value >> 32U);
        if ((gen == 0) || (slot >= m_fences.size()))
            return nullptr;
        FenceEntry& entry = m_fences[slot];
        if (!(entry.event != nullptr) || (entry.generation != gen))
            return nullptr;
        return &entry;
    }

    ClDeviceId m_device { nullptr }; ///< Selected OpenCL device.
    ClContext m_context { nullptr }; ///< Active OpenCL context.
    ClCommandQueue m_queue { nullptr }; ///< Active in-order compute command queue.
    ClCommandQueue m_transferQueue { nullptr }; ///< Secondary in-order SDMA/transfer command queue (`OCL-003`).
    std::vector<std::uint32_t> m_freeFenceSlots {}; ///< Reusable free-list indices into `m_fences`.
    std::vector<FenceEntry> m_fences {}; ///< Live `cl_event` fence slot table (`OCL-003`).
    ClProgram m_program { nullptr }; ///< Compiled kernel program.
    ClKernel m_kAdd { nullptr }; ///< `herald_add` kernel.
    ClKernel m_kRmsNorm { nullptr }; ///< `herald_rms_norm` kernel.
    ClKernel m_kSiluMul { nullptr }; ///< `herald_silu_mul` kernel.
    ClKernel m_kSoftmax { nullptr }; ///< `herald_softmax` kernel.
    ClKernel m_kRope { nullptr }; ///< `herald_rope` kernel.
    ClKernel m_kMatVecF32 { nullptr }; ///< `herald_matvec_f32` kernel.
    ClKernel m_kMatVecF32SplitK { nullptr }; ///< `herald_amd_gfx1200_matvec_f32_splitk` kernel (`OCL-005`).
    bool m_matVecF32Wave32 { false }; ///< `true` when `m_kMatVecF32` uses 1-Wave32/row override.
    ClKernel m_kMatVecF16 { nullptr }; ///< `herald_matvec_f16` kernel (`REQ-019`).
    ClKernel m_kMatMatF16 { nullptr }; ///< `herald_matmat_f16` kernel (`REQ-019`).
    ClKernel m_kPleNormGate { nullptr }; ///< `herald_ple_norm_gate` kernel (`REQ-019`).
    ClKernel m_kPleCircularConv1dAdd { nullptr }; ///< `herald_ple_circular_conv1d_add` kernel (`REQ-019`).
    ClKernel m_kHcUpCombine { nullptr }; ///< `herald_hc_up_combine` kernel (`REQ-019`).
    ClKernel m_kHcUpCombineQ80 { nullptr }; ///< `herald_hc_up_combine_q8_0` kernel (`REQ-019`).
    bool m_matVecF16Wave32 { false }; ///< `true` when `m_kMatVecF16` uses Wave32 override.
    bool m_hcUpCombineWave32 { false }; ///< `true` when `m_kHcUpCombine` uses Wave32 override.
    bool m_moeMatVecQ6KTwoRow { false }; ///< `true` when `m_kMoeMatVecQ6K` computes 2 rows per Wave32.
    bool m_headRmsNormSigMulWave32 { false }; ///< `true` when `m_kHeadRmsNormSigmoidMul` uses Wave32 override.
    bool m_qSplitNormRopeWave32 { false }; ///< `true` when `m_kQSplitNormRope` uses Wave32 override.
    ClKernel m_kQSplitNormRope { nullptr }; ///< `herald_q_split_norm_rope` fused kernel (`REQ-008`, `REQ-019`).
    ClKernel m_kMatVecQ4K { nullptr }; ///< `herald_matvec_q4_k` kernel.
    ClKernel m_kMatVecQ5K { nullptr }; ///< `herald_matvec_q5_k` kernel.
    ClKernel m_kMatVecQ6K { nullptr }; ///< `herald_matvec_q6_k` kernel.
    ClKernel m_kMatVecIQ4XS { nullptr }; ///< `herald_matvec_iq4_xs` kernel (`REQ-019`).
    ClKernel m_kMatMatIQ4XS { nullptr }; ///< `herald_matmat_iq4_xs` kernel (`REQ-019`).
    ClKernel m_kMatMatSmallIQ4XS { nullptr }; ///< `herald_amd_gfx1200_matmat_small_iq4_xs` kernel (`OCL-005`).
    ClKernel m_kMatMatWmmaIQ4XS { nullptr }; ///< `herald_amd_gfx1200_matmat_wmma_iq4_xs` kernel (`OCL-005`).
    ClKernel m_kMoeMatVecIqSub4 { nullptr }; ///< `herald_moe_matvec_iq_sub4` kernel (`REQ-019`).
    ClKernel m_kMoeFusedSwiGluIqSub4 { nullptr }; ///< `herald_moe_fused_swiglu_iq_sub4` kernel (`REQ-019`).
    ClKernel m_kMoeMatVecTieredIqSub4 { nullptr }; ///< `herald_moe_matvec_tiered_iq_sub4` kernel (`REQ-019`).
    /// @brief `herald_moe_fused_swiglu_tiered_iq_sub4` kernel (`REQ-019`).
    ClKernel m_kMoeFusedSwiGluTieredIqSub4 { nullptr };
    ClKernel m_kMoeDedupSwiGluIqSub4 { nullptr }; ///< `herald_amd_gfx1200_moe_dedup_swiglu_iq_sub4` kernel (`OCL-005`).
    ClKernel m_kMoeDedupMatVecIqSub4 { nullptr }; ///< `herald_amd_gfx1200_moe_dedup_matvec_iq_sub4` kernel (`OCL-005`).
    ClKernel m_kMoeWmmaSwiGluIqSub4 { nullptr }; ///< `herald_amd_gfx1200_moe_wmma_swiglu_iq_sub4` kernel (`OCL-005`).
    ClKernel m_kMoeWmmaIqSub4 { nullptr }; ///< `herald_amd_gfx1200_moe_wmma_iq_sub4` kernel (`OCL-005`).
    bool m_moeIqSub4FourRow { false }; ///< `true` when sub-4-bit `IQ*` MoE decode kernels compute 4 rows/workgroup.
    ClKernel m_kGatedDeltaNet { nullptr }; ///< `herald_gated_deltanet_step` kernel.
    ClKernel m_kGatedDeltaNetRDNA4 { nullptr }; ///< `herald_amd_gfx1200_gated_deltanet_step` kernel (`OCL-005`).
    ClKernel m_kGqaAttention { nullptr }; ///< `herald_gqa_attention` kernel.
    ClKernel m_kSplitInterleaved { nullptr }; ///< `herald_split_interleaved` kernel.
    ClKernel m_kHeadRmsNorm { nullptr }; ///< `herald_head_rms_norm` kernel.
    ClKernel m_kHeadRmsNormSigmoidMul { nullptr }; ///< `herald_head_rms_norm_sigmoid_mul` kernel (`REQ-019`).
    ClKernel m_kSigmoidMul { nullptr }; ///< `herald_sigmoid_mul` kernel.
    ClKernel m_kKvCacheAppend { nullptr }; ///< `herald_kv_cache_append` kernel.
    ClKernel m_kKvCacheAppendQuant { nullptr }; ///< `herald_kv_cache_append_quant` kernel.
    ClKernel m_kCausalConv1dSilu { nullptr }; ///< `herald_causal_conv1d_silu` kernel.
    ClKernel m_kDeltaNetPrepare { nullptr }; ///< `herald_deltanet_prepare` kernel.
    ClKernel m_kGatedRmsNormSilu { nullptr }; ///< `herald_gated_rms_norm_silu` kernel.
    ClKernel m_kAddRmsNorm { nullptr }; ///< `herald_add_rms_norm` kernel.
    ClKernel m_kFusedSwiGluQ4K { nullptr }; ///< `herald_fused_swiglu_q4_k` kernel.
    ClKernel m_kFusedSwiGluQ5K { nullptr }; ///< `herald_fused_swiglu_q5_k` kernel (`REQ-019`).
    ClKernel m_kFusedSwiGluQ6K { nullptr }; ///< `herald_fused_swiglu_q6_k` kernel (`REQ-019`).
    ClKernel m_kFusedSwiGluQ80 { nullptr }; ///< `herald_fused_swiglu_q8_0` kernel (`REQ-019`).
    ClKernel m_kEmbF32 { nullptr }; ///< `herald_embedding_lookup_f32` kernel.
    ClKernel m_kEmbQ4K { nullptr }; ///< `herald_embedding_lookup_q4_k` kernel.
    ClKernel m_kEmbQ5K { nullptr }; ///< `herald_embedding_lookup_q5_k` kernel.
    ClKernel m_kEmbQ6K { nullptr }; ///< `herald_embedding_lookup_q6_k` kernel.
    ClKernel m_kArgmaxStage1 { nullptr }; ///< `herald_argmax_stage1` kernel.
    ClKernel m_kArgmaxStage2 { nullptr }; ///< `herald_argmax_stage2` kernel.
    ClKernel m_kArgmaxBatchStage1 { nullptr }; ///< `herald_argmax_batch_stage1` kernel (`REQ-021`).
    ClKernel m_kArgmaxBatchStage2 { nullptr }; ///< `herald_argmax_batch_stage2` kernel (`REQ-021`).
    ClKernel m_kFilterLogits { nullptr }; ///< `herald_filter_logits_above` kernel.
    ClKernel m_kApplyTokenPenalties { nullptr }; ///< `herald_apply_token_penalties` kernel (`REQ-009`, `REQ-019`).
    ClKernel m_kTopKStage1 { nullptr }; ///< `herald_topk_stage1` kernel (`REQ-009`, `REQ-019`).
    ClKernel m_kTopKStage2 { nullptr }; ///< `herald_topk_stage2` kernel (`REQ-009`, `REQ-019`).
    ClKernel m_kTopKBatchStage1 { nullptr }; ///< `herald_topk_batch_stage1` kernel (`REQ-021`).
    ClKernel m_kTopKBatchStage2 { nullptr }; ///< `herald_topk_batch_stage2` kernel (`REQ-021`).
    ClKernel m_kCopyFloatSlice { nullptr }; ///< `herald_copy_float_slice` kernel.
    ClKernel m_kMatMatF32 { nullptr }; ///< `herald_matmat_f32` kernel.
    ClKernel m_kMatMatQ4K { nullptr }; ///< `herald_matmat_q4_k` kernel.
    ClKernel m_kMatMatQ5K { nullptr }; ///< `herald_matmat_q5_k` kernel.
    ClKernel m_kMatMatQ6K { nullptr }; ///< `herald_matmat_q6_k` kernel.
    ClKernel m_kEmbBatchF32 { nullptr }; ///< `herald_embedding_lookup_batch_f32` kernel.
    ClKernel m_kEmbBatchQ4K { nullptr }; ///< `herald_embedding_lookup_batch_q4_k` kernel.
    ClKernel m_kEmbBatchQ5K { nullptr }; ///< `herald_embedding_lookup_batch_q5_k` kernel.
    ClKernel m_kEmbBatchQ6K { nullptr }; ///< `herald_embedding_lookup_batch_q6_k` kernel.
    ClKernel m_kRmsNormBatch { nullptr }; ///< `herald_rms_norm_batch` kernel.
    ClKernel m_kAddRmsNormBatch { nullptr }; ///< `herald_add_rms_norm_batch` kernel.
    ClKernel m_kRopeBatch { nullptr }; ///< `herald_rope_batch` kernel.
    ClKernel m_kKvCacheAppendBatch { nullptr }; ///< `herald_kv_cache_append_batch` kernel.
    ClKernel m_kKvCacheAppendBatchQuant { nullptr }; ///< `herald_kv_cache_append_batch_quant` kernel.
    ClKernel m_kCausalConv1dSiluBatch { nullptr }; ///< `herald_causal_conv1d_silu_batch` kernel.
    ClKernel m_kDeltaNetPrepareBatch { nullptr }; ///< `herald_deltanet_prepare_batch` kernel.
    ClKernel m_kGatedDeltaNetBatch { nullptr }; ///< `herald_gated_deltanet_batch` kernel.
    ClKernel m_kGqaAttentionBatch { nullptr }; ///< `herald_gqa_attention_batch` kernel.
    ClKernel m_kGqaSplitKStage1 { nullptr }; ///< `herald_gqa_splitk_stage1` kernel.
    ClKernel m_kGqaSplitKCombine { nullptr }; ///< `herald_gqa_splitk_combine` kernel.
    ClKernel m_kMatVecQ80 { nullptr }; ///< `herald_matvec_q8_0` kernel.
    ClKernel m_kTallQ80 { nullptr }; ///< Independent attention and recurrent waves for `gfx1200` (`OCL-003-23`).
    ClKernel m_kOutputPair { nullptr }; ///< Paired output projection for `gfx1200` (`OCL-003-23`).
    ClKernel m_kMatVecQ80SplitK { nullptr }; ///< `herald_amd_gfx1200_matvec_q8_0_splitk` kernel (`OCL-005`).
    bool m_matVecQ80TwoRow { false }; ///< `true` when `m_kMatVecQ80` computes 2 rows per single Wave32.
    ClKernel m_kMatMatQ80 { nullptr }; ///< `herald_matmat_q8_0` kernel.
    ClKernel m_kMatMatSmallQ4K { nullptr }; ///< `herald_amd_gfx1200_matmat_small_q4_k` kernel.
    ClKernel m_kMatMatSmallQ5K { nullptr }; ///< `herald_amd_gfx1200_matmat_small_q5_k` kernel.
    ClKernel m_kMatMatSmallQ6K { nullptr }; ///< `herald_amd_gfx1200_matmat_small_q6_k` kernel.
    ClKernel m_kMatMatSmallQ80 { nullptr }; ///< `herald_amd_gfx1200_matmat_small_q8_0` kernel (`OCL-005`).
    ClKernel m_kMatMatWmmaF16 { nullptr }; ///< `herald_amd_gfx1200_matmat_wmma_f16` kernel (`OCL-005`).
    ClKernel m_kMatMatSmallF16 { nullptr }; ///< `herald_amd_gfx1200_matmat_small_f16` kernel (`OCL-005`).
    ClKernel m_kHcStreamMean { nullptr }; ///< `herald_hc_stream_mean` kernel (`REQ-021`).
    ClKernel m_kDflash2DynamicConv { nullptr }; ///< `herald_dflash2_dynamic_conv` kernel (`REQ-021`).
    ClKernel m_kMatMatWmmaQ4K { nullptr }; ///< `herald_amd_gfx1200_matmat_wmma_q4_k` kernel (`OCL-005`).
    ClKernel m_kMatMatWmmaQ5K { nullptr }; ///< `herald_amd_gfx1200_matmat_wmma_q5_k` kernel (`OCL-005`).
    ClKernel m_kMatMatWmmaQ6K { nullptr }; ///< `herald_amd_gfx1200_matmat_wmma_q6_k` kernel (`OCL-005`).
    ClKernel m_kGatedDeltaNetBatchRDNA4 { nullptr }; ///< `herald_amd_gfx1200_gated_deltanet_batch` kernel (`OCL-005`).
    /// @brief `herald_amd_gfx1200_gated_deltanet_wy_chunk16` kernel (`OCL-005`).
    ClKernel m_kGatedDeltaNetWyChunk16RDNA4 { nullptr };
    ClKernel m_kGqaFlashWmma256RDNA4 { nullptr }; ///< `herald_amd_gfx1200_gqa_flash_wmma_256` kernel (`OCL-005`).
    ClKernel m_kCausalConv1dSiluBatchSnap { nullptr }; ///< `herald_causal_conv1d_silu_batch_snap` kernel.
    ClKernel m_kGatedDeltaNetBatchSnap { nullptr }; ///< `herald_gated_deltanet_batch_snap` kernel.
    /// @brief `herald_amd_gfx1200_gated_deltanet_batch_snap` kernel (`OCL-005`).
    ClKernel m_kGatedDeltaNetBatchSnapRDNA4 { nullptr };
    ClKernel m_kGroupedRmsNorm { nullptr }; ///< `herald_grouped_rms_norm` kernel (`REQ-019`).
    ClKernel m_kHcActivateLo { nullptr }; ///< `herald_hc_activate_lo` kernel (`REQ-019`).
    ClKernel m_kHcCombineStreams { nullptr }; ///< `herald_hc_combine_streams` kernel (`REQ-019`).
    ClKernel m_kHcResidualInject { nullptr }; ///< `herald_hc_residual_inject` kernel (`REQ-019`).
    /// @brief `herald_hc_residual_inject_and_norm` kernel (`REQ-008`, `REQ-019`).
    ClKernel m_kHcResidualInjectAndNorm { nullptr };
    ClKernel m_kF32ToF16 { nullptr }; ///< `herald_f32_to_f16` kernel (`REQ-008`, `REQ-019`).
    ClKernel m_kF16ToF32 { nullptr }; ///< `herald_f16_to_f32` kernel (`REQ-008`, `REQ-019`).
    ClKernel m_kMoeTopKRouter { nullptr }; ///< `herald_moe_topk_router` kernel (`REQ-019`).
    ClKernel m_kMoeTopKRouterRDNA4 { nullptr }; ///< `herald_amd_gfx1200_moe_topk_router` kernel (`OCL-005`).
    ClKernel m_kMoeWeightedCombine { nullptr }; ///< `herald_moe_weighted_combine` kernel (`REQ-019`).
    ClKernel m_kMoeMatVecF32 { nullptr }; ///< `herald_moe_matvec_f32` kernel (`REQ-019`).
    ClKernel m_kMoeMatVecQ4K { nullptr }; ///< `herald_moe_matvec_q4_k` kernel (`REQ-019`).
    ClKernel m_kMoeMatVecQ5K { nullptr }; ///< `herald_moe_matvec_q5_k` kernel (`REQ-019`).
    ClKernel m_kMoeMatVecQ6K { nullptr }; ///< `herald_moe_matvec_q6_k` kernel (`REQ-019`).
    ClKernel m_kMoeMatVecQ80 { nullptr }; ///< `herald_moe_matvec_q8_0` kernel (`REQ-019`).
    ClKernel m_kMoeMatVecIQ4XS { nullptr }; ///< `herald_moe_matvec_iq4_xs` kernel (`REQ-019`).
    ClKernel m_kMoeFusedSwiGluQ4K { nullptr }; ///< `herald_moe_fused_swiglu_q4_k` kernel (`REQ-019`).
    ClKernel m_kMoeFusedSwiGluQ5K { nullptr }; ///< `herald_moe_fused_swiglu_q5_k` kernel (`REQ-019`).
    ClKernel m_kMoeFusedSwiGluIQ4XS { nullptr }; ///< `herald_moe_fused_swiglu_iq4_xs` kernel (`REQ-019`).
    ClKernel m_kMoeMatVecTieredQ4K { nullptr }; ///< `herald_moe_matvec_tiered_q4_k` kernel (`REQ-019`).
    ClKernel m_kMoeMatVecTieredQ5K { nullptr }; ///< `herald_moe_matvec_tiered_q5_k` kernel (`REQ-019`).
    ClKernel m_kMoeMatVecTieredQ6K { nullptr }; ///< `herald_moe_matvec_tiered_q6_k` kernel (`REQ-019`).
    ClKernel m_kMoeMatVecTieredIQ4XS { nullptr }; ///< `herald_moe_matvec_tiered_iq4_xs` kernel (`REQ-019`).
    ClKernel m_kMoeFusedSwiGluTieredQ4K { nullptr }; ///< `herald_moe_fused_swiglu_tiered_q4_k` kernel (`REQ-019`).
    ClKernel m_kMoeFusedSwiGluTieredQ5K { nullptr }; ///< `herald_moe_fused_swiglu_tiered_q5_k` kernel (`REQ-019`).
    ClKernel m_kMoeFusedSwiGluTieredIQ4XS { nullptr }; ///< `herald_moe_fused_swiglu_tiered_iq4_xs` kernel (`REQ-019`).
    std::size_t m_pinnedAllocatedBytes { 0 }; ///< Total bytes currently allocated in `PinnedHostZeroCopy` buffers.
    std::size_t m_deviceAllocatedBytes { 0 }; ///< Total bytes currently allocated in `DeviceLocal` `cl_mem` buffers.
    std::string m_sysfsVramUsedPath {}; ///< Cached Linux DRM sysfs `mem_info_vram_used` path when available.
    ClKernel m_kCopyFloatSliceBatch { nullptr }; ///< `herald_copy_float_slice_batch` kernel (`REQ-008`, `REQ-019`).
    ClKernel m_kMatMatWmmaQ80 { nullptr }; ///< `herald_amd_gfx1200_matmat_wmma_q8_0` kernel (`REQ-008`, `REQ-019`).
    /// @brief `herald_moe_build_schedule` CSR scheduler kernel (`REQ-008`, `REQ-019`).
    ClKernel m_kMoeBuildSchedule { nullptr };
    ClKernel m_kMoeWmmaSwiGluQ4K { nullptr }; ///< `herald_amd_gfx1200_moe_wmma_swiglu_q4_k` kernel (`OCL-005`).
    ClKernel m_kMoeWmmaSwiGluQ5K { nullptr }; ///< `herald_amd_gfx1200_moe_wmma_swiglu_q5_k` kernel (`OCL-005`).
    ClKernel m_kMoeWmmaSwiGluIQ4XS { nullptr }; ///< `herald_amd_gfx1200_moe_wmma_swiglu_iq4_xs` kernel (`OCL-005`).
    ClKernel m_kMoeWmmaQ4K { nullptr }; ///< `herald_amd_gfx1200_moe_wmma_q4_k` kernel (`OCL-005`).
    ClKernel m_kMoeWmmaQ5K { nullptr }; ///< `herald_amd_gfx1200_moe_wmma_q5_k` kernel (`OCL-005`).
    ClKernel m_kMoeWmmaQ6K { nullptr }; ///< `herald_amd_gfx1200_moe_wmma_q6_k` kernel (`OCL-005`).
    ClKernel m_kMoeWmmaIQ4XS { nullptr }; ///< `herald_amd_gfx1200_moe_wmma_iq4_xs` kernel (`OCL-005`).
    /// @brief `herald_head_rms_norm_rope` fused norm+RoPE kernel (`REQ-008`, `REQ-019`).
    ClKernel m_kHeadRmsNormRope { nullptr };
    /// @brief `herald_k_norm_rope_kv_store` fused K norm+RoPE+KV store (`REQ-008`, `REQ-019`).
    ClKernel m_kKNormRopeKvStore { nullptr };
    ClKernel m_kMtpConcatHc { nullptr }; ///< `herald_mtp_concat_hc` Qwen4 MTP concat kernel (`REQ-008`, `REQ-019`).
    ClKernel m_kQsaPoolKeys { nullptr }; ///< `herald_qsa_pool_keys` QSA block pooling kernel (`REQ-008`, `REQ-019`).
    /// @brief `herald_qsa_update_raw_ring` QSA raw ring update (`REQ-008`, `REQ-019`).
    ClKernel m_kQsaUpdateRawRing { nullptr };
    ClKernel m_kQsaScorePools { nullptr }; ///< `herald_qsa_score_pools` QSA indexer scoring (`REQ-008`, `REQ-019`).
    /// @brief `herald_amd_gfx1200_qsa_score_pools_wmma` RDNA 4 WMMA prefill scorer (`REQ-008`, `REQ-019`, `OCL-005`).
    ClKernel m_kQsaScorePoolsWmma { nullptr };
    /// @brief `herald_amd_gfx1200_qsa_score_pools_wave32` Wave32 decode scorer (`REQ-008`, `REQ-019`, `OCL-005`).
    ClKernel m_kQsaScorePoolsWave32 { nullptr };
    /// @brief `herald_qsa_select_topk_pools` radix top-K selector (`REQ-008`, `REQ-019`).
    ClKernel m_kQsaSelectTopKPools { nullptr };
    /// @brief `herald_gqa_attention_sparse` generic sparse decode (`REQ-008`, `REQ-019`).
    ClKernel m_kGqaAttentionSparse { nullptr };
    /// @brief `herald_gqa_attention_batch_sparse` generic sparse batch (`REQ-008`, `REQ-019`).
    ClKernel m_kGqaAttentionBatchSparse { nullptr };
    /// @brief `herald_amd_gfx1200_gqa_sparse_splitk_stage1` Wave32 override (`OCL-005`).
    ClKernel m_kGqaSparseSplitKStage1RDNA4 { nullptr };
    ClKernel m_kGqaBatchSparseRDNA4 { nullptr }; ///< `herald_amd_gfx1200_gqa_batch_sparse` Wave32 override (`OCL-005`).
    ClKernel m_kGqaBatchRDNA4 { nullptr }; ///< `herald_amd_gfx1200_gqa_attention_batch` Wave32 override (`OCL-005`).
    ClMem m_qsaScoresBuf { nullptr }; ///< Lazily grown internal QSA score scratch `[batch * maxPools]` floats.
    std::size_t m_qsaScoresCap { 0 }; ///< Capacity of `m_qsaScoresBuf` in bytes.
    ClMem m_pinnedBuf { nullptr }; ///< Persistent host-accessible `CL_MEM_ALLOC_HOST_PTR` staging buffer.
    std::byte* m_pinnedPtr { nullptr }; ///< Mapped host pointer for `m_pinnedBuf`, or `nullptr` if unavailable.
    std::size_t m_pinnedSize { 0 }; ///< Size of `m_pinnedBuf` in bytes.
    mutable ClEvent m_pinnedWriteEvent { nullptr }; ///< In-flight async H2D write event guarding `m_pinnedPtr`.
    /// @brief `herald_amd_gfx1200_moe_matvec_q5_k_smallk` half-warp K=512 kernel (`OCL-005`).
    ClKernel m_kMoeMatVecQ5KSmallK { nullptr };
    /// @brief `herald_amd_gfx1200_moe_dedup_swiglu_q4_k` CSR small-batch kernel (`OCL-005`).
    ClKernel m_kMoeDedupSwiGluQ4K { nullptr };
    /// @brief `herald_amd_gfx1200_moe_dedup_swiglu_q5_k` CSR small-batch kernel (`OCL-005`).
    ClKernel m_kMoeDedupSwiGluQ5K { nullptr };
    /// @brief `herald_amd_gfx1200_moe_dedup_swiglu_iq4_xs` CSR small-batch kernel (`OCL-005`).
    ClKernel m_kMoeDedupSwiGluIQ4XS { nullptr };
    /// @brief `herald_amd_gfx1200_moe_dedup_matvec_q4_k` CSR small-batch kernel (`OCL-005`).
    ClKernel m_kMoeDedupMatVecQ4K { nullptr };
    /// @brief `herald_amd_gfx1200_moe_dedup_matvec_q5_k` CSR small-batch kernel (`OCL-005`).
    ClKernel m_kMoeDedupMatVecQ5K { nullptr };
    /// @brief `herald_amd_gfx1200_moe_dedup_matvec_q6_k` CSR small-batch kernel (`OCL-005`).
    ClKernel m_kMoeDedupMatVecQ6K { nullptr };
    /// @brief `herald_amd_gfx1200_moe_dedup_matvec_iq4_xs` CSR small-batch kernel (`OCL-005`).
    ClKernel m_kMoeDedupMatVecIQ4XS { nullptr };
    std::size_t m_globalMemBytes { 0 }; ///< Queried `CL_DEVICE_GLOBAL_MEM_SIZE` in bytes.
    compute::DeviceTopologyInfo m_topology {}; ///< Queried free-VRAM and upstream PCIe topology snapshot.
    ClMem m_argmaxVals { nullptr }; ///< Internal `8 * 64`-float argmax stage-1 scratch (not in `m_buffers`).
    ClMem m_argmaxIds { nullptr }; ///< Internal `8 * 64`-uint32 argmax stage-1 scratch (not in `m_buffers`).
    ClMem m_topKStage1Vals { nullptr }; ///< Internal `8 * 64 * 256`-float top-K stage-1 scratch (not in `m_buffers`).
    ClMem m_topKStage1Ids { nullptr }; ///< Internal `8 * 64 * 256`-uint32 top-K stage-1 scratch (not in `m_buffers`).
    ClMem m_gqaPartialOut { nullptr }; ///< Internal Split-K GQA partial numerator scratch (`64*16*256` floats).
    ClMem m_gqaPartialMax { nullptr }; ///< Internal Split-K GQA partial max scratch (`64*16` floats).
    ClMem m_gqaPartialDenom { nullptr }; ///< Internal Split-K GQA partial denom scratch (`64*16` floats).
    compute::BackendInfo m_info {}; ///< Backend and device metadata.
    std::string m_buildLog {}; ///< OpenCL program build log.
    std::size_t m_liveBuffers { 0 }; ///< Count of currently live `cl_mem` entries in `m_buffers`.
    std::vector<std::uint32_t> m_freeSlots {}; ///< Reusable free-list indices into `m_buffers`.
    std::vector<BufferEntry> m_buffers {}; ///< `O(1)` generation-tagged `cl_mem` buffer slot table.
};

} // namespace opencl
