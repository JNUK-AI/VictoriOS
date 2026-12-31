// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / OCL-001, OCL-002, OCL-003, OCL-005.
#include "OpenCLBackendInternal.hpp"

#include "opencl/Kernels.hpp"

#include <array>
#include <string_view>
#include <vector>

namespace opencl {

namespace detail {

/// @brief Maps an OpenCL kernel symbol name to its `OpenCLBackend` member pointer.
/// @satisfies OCL-003-04
struct KernelBinding {
    const char* name; ///< Exported OpenCL C kernel symbol name.
    ClKernel OpenCLBackend::* slot; ///< Target member slot on `OpenCLBackend`.
};

/// @brief Static tables of generic and profile-specific OpenCL kernel bindings.
/// @satisfies OCL-003-04
struct KernelRegistry {
    /// @brief Generic OpenCL 1.2 kernel bindings resolved for every device profile.
    static constexpr std::array<KernelBinding, 114> kGenericBindings { {
        { "herald_add", &OpenCLBackend::m_kAdd },
        { "herald_rms_norm", &OpenCLBackend::m_kRmsNorm },
        { "herald_silu_mul", &OpenCLBackend::m_kSiluMul },
        { "herald_softmax", &OpenCLBackend::m_kSoftmax },
        { "herald_rope", &OpenCLBackend::m_kRope },
        { "herald_matvec_f32", &OpenCLBackend::m_kMatVecF32 },
        { "herald_matvec_f16", &OpenCLBackend::m_kMatVecF16 },
        { "herald_matmat_f16", &OpenCLBackend::m_kMatMatF16 },
        { "herald_ple_norm_gate", &OpenCLBackend::m_kPleNormGate },
        { "herald_ple_circular_conv1d_add", &OpenCLBackend::m_kPleCircularConv1dAdd },
        { "herald_hc_up_combine", &OpenCLBackend::m_kHcUpCombine },
        { "herald_hc_up_combine_q8_0", &OpenCLBackend::m_kHcUpCombineQ80 },
        { "herald_matvec_q4_k", &OpenCLBackend::m_kMatVecQ4K },
        { "herald_matvec_q5_k", &OpenCLBackend::m_kMatVecQ5K },
        { "herald_matvec_q6_k", &OpenCLBackend::m_kMatVecQ6K },
        { "herald_matvec_iq4_xs", &OpenCLBackend::m_kMatVecIQ4XS },
        { "herald_matmat_iq4_xs", &OpenCLBackend::m_kMatMatIQ4XS },
        { "herald_q_split_norm_rope", &OpenCLBackend::m_kQSplitNormRope },
        { "herald_gated_deltanet_step", &OpenCLBackend::m_kGatedDeltaNet },
        { "herald_gqa_attention", &OpenCLBackend::m_kGqaAttention },
        { "herald_split_interleaved", &OpenCLBackend::m_kSplitInterleaved },
        { "herald_head_rms_norm", &OpenCLBackend::m_kHeadRmsNorm },
        { "herald_head_rms_norm_sigmoid_mul", &OpenCLBackend::m_kHeadRmsNormSigmoidMul },
        { "herald_sigmoid_mul", &OpenCLBackend::m_kSigmoidMul },
        { "herald_kv_cache_append", &OpenCLBackend::m_kKvCacheAppend },
        { "herald_kv_cache_append_quant", &OpenCLBackend::m_kKvCacheAppendQuant },
        { "herald_causal_conv1d_silu", &OpenCLBackend::m_kCausalConv1dSilu },
        { "herald_deltanet_prepare", &OpenCLBackend::m_kDeltaNetPrepare },
        { "herald_gated_rms_norm_silu", &OpenCLBackend::m_kGatedRmsNormSilu },
        { "herald_add_rms_norm", &OpenCLBackend::m_kAddRmsNorm },
        { "herald_fused_swiglu_q4_k", &OpenCLBackend::m_kFusedSwiGluQ4K },
        { "herald_fused_swiglu_q5_k", &OpenCLBackend::m_kFusedSwiGluQ5K },
        { "herald_fused_swiglu_q6_k", &OpenCLBackend::m_kFusedSwiGluQ6K },
        { "herald_fused_swiglu_q8_0", &OpenCLBackend::m_kFusedSwiGluQ80 },
        { "herald_embedding_lookup_f32", &OpenCLBackend::m_kEmbF32 },
        { "herald_embedding_lookup_q4_k", &OpenCLBackend::m_kEmbQ4K },
        { "herald_embedding_lookup_q5_k", &OpenCLBackend::m_kEmbQ5K },
        { "herald_embedding_lookup_q6_k", &OpenCLBackend::m_kEmbQ6K },
        { "herald_argmax_stage1", &OpenCLBackend::m_kArgmaxStage1 },
        { "herald_argmax_stage2", &OpenCLBackend::m_kArgmaxStage2 },
        { "herald_argmax_batch_stage1", &OpenCLBackend::m_kArgmaxBatchStage1 },
        { "herald_argmax_batch_stage2", &OpenCLBackend::m_kArgmaxBatchStage2 },
        { "herald_filter_logits_above", &OpenCLBackend::m_kFilterLogits },
        { "herald_apply_token_penalties", &OpenCLBackend::m_kApplyTokenPenalties },
        { "herald_topk_stage1", &OpenCLBackend::m_kTopKStage1 },
        { "herald_topk_stage2", &OpenCLBackend::m_kTopKStage2 },
        { "herald_topk_batch_stage1", &OpenCLBackend::m_kTopKBatchStage1 },
        { "herald_topk_batch_stage2", &OpenCLBackend::m_kTopKBatchStage2 },
        { "herald_copy_float_slice", &OpenCLBackend::m_kCopyFloatSlice },
        { "herald_matmat_f32", &OpenCLBackend::m_kMatMatF32 },
        { "herald_matmat_q4_k", &OpenCLBackend::m_kMatMatQ4K },
        { "herald_matmat_q5_k", &OpenCLBackend::m_kMatMatQ5K },
        { "herald_matmat_q6_k", &OpenCLBackend::m_kMatMatQ6K },
        { "herald_embedding_lookup_batch_f32", &OpenCLBackend::m_kEmbBatchF32 },
        { "herald_embedding_lookup_batch_q4_k", &OpenCLBackend::m_kEmbBatchQ4K },
        { "herald_embedding_lookup_batch_q5_k", &OpenCLBackend::m_kEmbBatchQ5K },
        { "herald_embedding_lookup_batch_q6_k", &OpenCLBackend::m_kEmbBatchQ6K },
        { "herald_rms_norm_batch", &OpenCLBackend::m_kRmsNormBatch },
        { "herald_add_rms_norm_batch", &OpenCLBackend::m_kAddRmsNormBatch },
        { "herald_rope_batch", &OpenCLBackend::m_kRopeBatch },
        { "herald_kv_cache_append_batch", &OpenCLBackend::m_kKvCacheAppendBatch },
        { "herald_kv_cache_append_batch_quant", &OpenCLBackend::m_kKvCacheAppendBatchQuant },
        { "herald_causal_conv1d_silu_batch", &OpenCLBackend::m_kCausalConv1dSiluBatch },
        { "herald_deltanet_prepare_batch", &OpenCLBackend::m_kDeltaNetPrepareBatch },
        { "herald_gated_deltanet_batch", &OpenCLBackend::m_kGatedDeltaNetBatch },
        { "herald_gqa_attention_batch", &OpenCLBackend::m_kGqaAttentionBatch },
        { "herald_matvec_q8_0", &OpenCLBackend::m_kMatVecQ80 },
        { "herald_matmat_q8_0", &OpenCLBackend::m_kMatMatQ80 },
        { "herald_causal_conv1d_silu_batch_snap", &OpenCLBackend::m_kCausalConv1dSiluBatchSnap },
        { "herald_gated_deltanet_batch_snap", &OpenCLBackend::m_kGatedDeltaNetBatchSnap },
        { "herald_grouped_rms_norm", &OpenCLBackend::m_kGroupedRmsNorm },
        { "herald_hc_activate_lo", &OpenCLBackend::m_kHcActivateLo },
        { "herald_hc_combine_streams", &OpenCLBackend::m_kHcCombineStreams },
        { "herald_hc_stream_mean", &OpenCLBackend::m_kHcStreamMean },
        { "herald_dflash2_dynamic_conv", &OpenCLBackend::m_kDflash2DynamicConv },
        { "herald_hc_residual_inject", &OpenCLBackend::m_kHcResidualInject },
        { "herald_hc_residual_inject_and_norm", &OpenCLBackend::m_kHcResidualInjectAndNorm },
        { "herald_f32_to_f16", &OpenCLBackend::m_kF32ToF16 },
        { "herald_f16_to_f32", &OpenCLBackend::m_kF16ToF32 },
        { "herald_head_rms_norm_rope", &OpenCLBackend::m_kHeadRmsNormRope },
        { "herald_k_norm_rope_kv_store", &OpenCLBackend::m_kKNormRopeKvStore },
        { "herald_mtp_concat_hc", &OpenCLBackend::m_kMtpConcatHc },
        { "herald_qsa_pool_keys", &OpenCLBackend::m_kQsaPoolKeys },
        { "herald_qsa_update_raw_ring", &OpenCLBackend::m_kQsaUpdateRawRing },
        { "herald_qsa_score_pools", &OpenCLBackend::m_kQsaScorePools },
        { "herald_qsa_select_topk_pools", &OpenCLBackend::m_kQsaSelectTopKPools },
        { "herald_gqa_attention_sparse", &OpenCLBackend::m_kGqaAttentionSparse },
        { "herald_gqa_attention_batch_sparse", &OpenCLBackend::m_kGqaAttentionBatchSparse },
        { "herald_moe_topk_router", &OpenCLBackend::m_kMoeTopKRouter },
        { "herald_moe_weighted_combine", &OpenCLBackend::m_kMoeWeightedCombine },
        { "herald_moe_matvec_f32", &OpenCLBackend::m_kMoeMatVecF32 },
        { "herald_moe_matvec_q4_k", &OpenCLBackend::m_kMoeMatVecQ4K },
        { "herald_moe_matvec_q5_k", &OpenCLBackend::m_kMoeMatVecQ5K },
        { "herald_moe_matvec_q6_k", &OpenCLBackend::m_kMoeMatVecQ6K },
        { "herald_moe_matvec_q8_0", &OpenCLBackend::m_kMoeMatVecQ80 },
        { "herald_moe_matvec_iq4_xs", &OpenCLBackend::m_kMoeMatVecIQ4XS },
        { "herald_moe_fused_swiglu_q4_k", &OpenCLBackend::m_kMoeFusedSwiGluQ4K },
        { "herald_moe_fused_swiglu_q5_k", &OpenCLBackend::m_kMoeFusedSwiGluQ5K },
        { "herald_moe_fused_swiglu_iq4_xs", &OpenCLBackend::m_kMoeFusedSwiGluIQ4XS },
        { "herald_moe_matvec_tiered_q4_k", &OpenCLBackend::m_kMoeMatVecTieredQ4K },
        { "herald_moe_matvec_tiered_q5_k", &OpenCLBackend::m_kMoeMatVecTieredQ5K },
        { "herald_moe_matvec_tiered_q6_k", &OpenCLBackend::m_kMoeMatVecTieredQ6K },
        { "herald_moe_matvec_tiered_iq4_xs", &OpenCLBackend::m_kMoeMatVecTieredIQ4XS },
        { "herald_moe_fused_swiglu_tiered_q4_k", &OpenCLBackend::m_kMoeFusedSwiGluTieredQ4K },
        { "herald_moe_fused_swiglu_tiered_q5_k", &OpenCLBackend::m_kMoeFusedSwiGluTieredQ5K },
        { "herald_moe_fused_swiglu_tiered_iq4_xs", &OpenCLBackend::m_kMoeFusedSwiGluTieredIQ4XS },
        { "herald_copy_float_slice_batch", &OpenCLBackend::m_kCopyFloatSliceBatch },
        { "herald_moe_build_schedule", &OpenCLBackend::m_kMoeBuildSchedule },
        { "herald_moe_matvec_iq_sub4", &OpenCLBackend::m_kMoeMatVecIqSub4 },
        { "herald_moe_fused_swiglu_iq_sub4", &OpenCLBackend::m_kMoeFusedSwiGluIqSub4 },
        { "herald_moe_matvec_tiered_iq_sub4", &OpenCLBackend::m_kMoeMatVecTieredIqSub4 },
        { "herald_moe_fused_swiglu_tiered_iq_sub4", &OpenCLBackend::m_kMoeFusedSwiGluTieredIqSub4 },
        { "herald_moe_matvec_qblock", &OpenCLBackend::m_kMoeMatVecQblock },
        { "herald_moe_matvec_tiered_qblock", &OpenCLBackend::m_kMoeMatVecTieredQblock },
    } };

    /// @brief AMD `gfx1200` override bindings replacing generic kernel slots.
    static constexpr std::array<KernelBinding, 38> kGfx1200Overrides { {
        { "herald_amd_gfx1200_qsa_select_topk_pools", &OpenCLBackend::m_kQsaSelectTopKPools },
        { "herald_amd_gfx1200_matvec_q4_k", &OpenCLBackend::m_kMatVecQ4K },
        { "herald_amd_gfx1200_matvec_f16", &OpenCLBackend::m_kMatVecF16 },
        { "herald_amd_gfx1200_hc_up_combine", &OpenCLBackend::m_kHcUpCombine },
        { "herald_amd_gfx1200_hc_up_combine_q8_0", &OpenCLBackend::m_kHcUpCombineQ80 },
        { "herald_amd_gfx1200_hc_residual_inject_and_norm", &OpenCLBackend::m_kHcResidualInjectAndNorm },
        { "herald_amd_gfx1200_head_rms_norm_sigmoid_mul", &OpenCLBackend::m_kHeadRmsNormSigmoidMul },
        { "herald_amd_gfx1200_matvec_q5_k", &OpenCLBackend::m_kMatVecQ5K },
        { "herald_amd_gfx1200_matvec_q6_k", &OpenCLBackend::m_kMatVecQ6K },
        { "herald_amd_gfx1200_matvec_f32", &OpenCLBackend::m_kMatVecF32 },
        { "herald_amd_gfx1200_matvec_q8_0", &OpenCLBackend::m_kMatVecQ80 },
        { "herald_amd_gfx1200_fused_swiglu_q4_k", &OpenCLBackend::m_kFusedSwiGluQ4K },
        { "herald_amd_gfx1200_fused_swiglu_q5_k", &OpenCLBackend::m_kFusedSwiGluQ5K },
        { "herald_amd_gfx1200_fused_swiglu_q6_k", &OpenCLBackend::m_kFusedSwiGluQ6K },
        { "herald_amd_gfx1200_fused_swiglu_q8_0", &OpenCLBackend::m_kFusedSwiGluQ80 },
        { "herald_amd_gfx1200_moe_matvec_q4_k", &OpenCLBackend::m_kMoeMatVecQ4K },
        { "herald_amd_gfx1200_moe_matvec_q5_k", &OpenCLBackend::m_kMoeMatVecQ5K },
        { "herald_amd_gfx1200_moe_matvec_q6_k", &OpenCLBackend::m_kMoeMatVecQ6K },
        { "herald_amd_gfx1200_moe_matvec_q8_0", &OpenCLBackend::m_kMoeMatVecQ80 },
        { "herald_amd_gfx1200_moe_matvec_iq4_xs", &OpenCLBackend::m_kMoeMatVecIQ4XS },
        { "herald_amd_gfx1200_moe_fused_swiglu_q4_k", &OpenCLBackend::m_kMoeFusedSwiGluQ4K },
        { "herald_amd_gfx1200_moe_fused_swiglu_q5_k", &OpenCLBackend::m_kMoeFusedSwiGluQ5K },
        { "herald_amd_gfx1200_moe_fused_swiglu_iq4_xs", &OpenCLBackend::m_kMoeFusedSwiGluIQ4XS },
        { "herald_amd_gfx1200_moe_matvec_tiered_q4_k", &OpenCLBackend::m_kMoeMatVecTieredQ4K },
        { "herald_amd_gfx1200_moe_matvec_tiered_q5_k", &OpenCLBackend::m_kMoeMatVecTieredQ5K },
        { "herald_amd_gfx1200_moe_matvec_tiered_q6_k", &OpenCLBackend::m_kMoeMatVecTieredQ6K },
        { "herald_amd_gfx1200_moe_matvec_tiered_iq4_xs", &OpenCLBackend::m_kMoeMatVecTieredIQ4XS },
        { "herald_amd_gfx1200_moe_fused_swiglu_tiered_q4_k", &OpenCLBackend::m_kMoeFusedSwiGluTieredQ4K },
        { "herald_amd_gfx1200_moe_fused_swiglu_tiered_q5_k", &OpenCLBackend::m_kMoeFusedSwiGluTieredQ5K },
        { "herald_amd_gfx1200_moe_fused_swiglu_tiered_iq4_xs", &OpenCLBackend::m_kMoeFusedSwiGluTieredIQ4XS },
        { "herald_amd_gfx1200_q_split_norm_rope", &OpenCLBackend::m_kQSplitNormRope },
        { "herald_amd_gfx1200_matvec_iq4_xs", &OpenCLBackend::m_kMatVecIQ4XS },
        { "herald_amd_gfx1200_moe_matvec_iq_sub4", &OpenCLBackend::m_kMoeMatVecIqSub4 },
        { "herald_amd_gfx1200_moe_fused_swiglu_iq_sub4", &OpenCLBackend::m_kMoeFusedSwiGluIqSub4 },
        { "herald_amd_gfx1200_moe_matvec_tiered_iq_sub4", &OpenCLBackend::m_kMoeMatVecTieredIqSub4 },
        { "herald_amd_gfx1200_moe_fused_swiglu_tiered_iq_sub4", &OpenCLBackend::m_kMoeFusedSwiGluTieredIqSub4 },
        { "herald_amd_gfx1200_moe_matvec_qblock", &OpenCLBackend::m_kMoeMatVecQblock },
        { "herald_amd_gfx1200_moe_matvec_tiered_qblock", &OpenCLBackend::m_kMoeMatVecTieredQblock },
    } };

    /// @brief Additional AMD `gfx1200` specialised kernel bindings.
    static constexpr std::array<KernelBinding, 51> kGfx1200Extras { {
        { "herald_amd_gfx1200_moe_topk_router", &OpenCLBackend::m_kMoeTopKRouterRDNA4 },
        { "herald_amd_gfx1200_deltanet_prepare", &OpenCLBackend::m_kDeltaPrepareWave },
        { "herald_amd_gfx1200_gated_deltanet_step", &OpenCLBackend::m_kGatedDeltaNetRDNA4 },
        { "herald_amd_gfx1200_matvec_f32_splitk", &OpenCLBackend::m_kMatVecF32SplitK },
        { "herald_amd_gfx1200_tall_q8_0", &OpenCLBackend::m_kTallQ80 },
        { "herald_amd_gfx1200_output_pair", &OpenCLBackend::m_kOutputPair },
        { "herald_amd_gfx1200_matvec_q8_0_splitk", &OpenCLBackend::m_kMatVecQ80SplitK },
        { "herald_amd_gfx1200_matmat_small_q4_k", &OpenCLBackend::m_kMatMatSmallQ4K },
        { "herald_amd_gfx1200_matmat_small_q5_k", &OpenCLBackend::m_kMatMatSmallQ5K },
        { "herald_amd_gfx1200_matmat_small_q6_k", &OpenCLBackend::m_kMatMatSmallQ6K },
        { "herald_amd_gfx1200_matmat_wmma_f16", &OpenCLBackend::m_kMatMatWmmaF16 },
        { "herald_amd_gfx1200_matmat_small_f16", &OpenCLBackend::m_kMatMatSmallF16 },
        { "herald_amd_gfx1200_matmat_wmma_q4_k", &OpenCLBackend::m_kMatMatWmmaQ4K },
        { "herald_amd_gfx1200_matmat_wmma_q5_k", &OpenCLBackend::m_kMatMatWmmaQ5K },
        { "herald_amd_gfx1200_matmat_wmma_q6_k", &OpenCLBackend::m_kMatMatWmmaQ6K },
        { "herald_amd_gfx1200_gated_deltanet_batch", &OpenCLBackend::m_kGatedDeltaNetBatchRDNA4 },
        { "herald_amd_gfx1200_gated_deltanet_batch_snap", &OpenCLBackend::m_kGatedDeltaNetBatchSnapRDNA4 },
        { "herald_amd_gfx1200_gated_deltanet_wy_chunk16", &OpenCLBackend::m_kGatedDeltaNetWyChunk16RDNA4 },
        { "herald_amd_gfx1200_gqa_flash_wmma_256", &OpenCLBackend::m_kGqaFlashWmma256RDNA4 },
        { "herald_amd_gfx1200_gqa_splitk_stage1", &OpenCLBackend::m_kGqaSplitKStage1 },
        { "herald_amd_gfx1200_gqa_sparse_splitk_stage1", &OpenCLBackend::m_kGqaSparseSplitKStage1RDNA4 },
        { "herald_amd_gfx1200_gqa_batch_sparse", &OpenCLBackend::m_kGqaBatchSparseRDNA4 },
        { "herald_amd_gfx1200_gqa_attention_batch", &OpenCLBackend::m_kGqaBatchRDNA4 },
        { "herald_amd_gfx1200_gqa_splitk_combine", &OpenCLBackend::m_kGqaSplitKCombine },
        { "herald_amd_gfx1200_matmat_wmma_q8_0", &OpenCLBackend::m_kMatMatWmmaQ80 },
        { "herald_amd_gfx1200_moe_wmma_swiglu_q4_k", &OpenCLBackend::m_kMoeWmmaSwiGluQ4K },
        { "herald_amd_gfx1200_moe_wmma_swiglu_q5_k", &OpenCLBackend::m_kMoeWmmaSwiGluQ5K },
        { "herald_amd_gfx1200_moe_wmma_swiglu_iq4_xs", &OpenCLBackend::m_kMoeWmmaSwiGluIQ4XS },
        { "herald_amd_gfx1200_moe_wmma_q4_k", &OpenCLBackend::m_kMoeWmmaQ4K },
        { "herald_amd_gfx1200_moe_wmma_q5_k", &OpenCLBackend::m_kMoeWmmaQ5K },
        { "herald_amd_gfx1200_moe_wmma_q6_k", &OpenCLBackend::m_kMoeWmmaQ6K },
        { "herald_amd_gfx1200_moe_wmma_iq4_xs", &OpenCLBackend::m_kMoeWmmaIQ4XS },
        { "herald_amd_gfx1200_moe_matvec_q5_k_smallk", &OpenCLBackend::m_kMoeMatVecQ5KSmallK },
        { "herald_amd_gfx1200_moe_dedup_swiglu_q4_k", &OpenCLBackend::m_kMoeDedupSwiGluQ4K },
        { "herald_amd_gfx1200_moe_dedup_swiglu_q5_k", &OpenCLBackend::m_kMoeDedupSwiGluQ5K },
        { "herald_amd_gfx1200_moe_dedup_swiglu_iq4_xs", &OpenCLBackend::m_kMoeDedupSwiGluIQ4XS },
        { "herald_amd_gfx1200_moe_dedup_matvec_q4_k", &OpenCLBackend::m_kMoeDedupMatVecQ4K },
        { "herald_amd_gfx1200_moe_dedup_matvec_q5_k", &OpenCLBackend::m_kMoeDedupMatVecQ5K },
        { "herald_amd_gfx1200_moe_dedup_matvec_q6_k", &OpenCLBackend::m_kMoeDedupMatVecQ6K },
        { "herald_amd_gfx1200_moe_dedup_matvec_iq4_xs", &OpenCLBackend::m_kMoeDedupMatVecIQ4XS },
        { "herald_amd_gfx1200_qsa_score_pools_wmma", &OpenCLBackend::m_kQsaScorePoolsWmma },
        { "herald_amd_gfx1200_qsa_score_pools_wave32", &OpenCLBackend::m_kQsaScorePoolsWave32 },
        { "herald_amd_gfx1200_matmat_small_q8_0", &OpenCLBackend::m_kMatMatSmallQ80 },
        { "herald_amd_gfx1200_matmat_small_iq4_xs", &OpenCLBackend::m_kMatMatSmallIQ4XS },
        { "herald_amd_gfx1200_matmat_wmma_iq4_xs", &OpenCLBackend::m_kMatMatWmmaIQ4XS },
        { "herald_amd_gfx1200_moe_dedup_swiglu_iq_sub4", &OpenCLBackend::m_kMoeDedupSwiGluIqSub4 },
        { "herald_amd_gfx1200_moe_dedup_matvec_iq_sub4", &OpenCLBackend::m_kMoeDedupMatVecIqSub4 },
        { "herald_amd_gfx1200_moe_wmma_swiglu_iq_sub4", &OpenCLBackend::m_kMoeWmmaSwiGluIqSub4 },
        { "herald_amd_gfx1200_moe_wmma_iq_sub4", &OpenCLBackend::m_kMoeWmmaIqSub4 },
        { "herald_amd_gfx1200_moe_wmma_qblock", &OpenCLBackend::m_kMoeWmmaQblock },
        { "herald_amd_gfx1200_moe_dedup_matvec_qblock", &OpenCLBackend::m_kMoeDedupMatVecQblock },
    } };
};

} // namespace detail

namespace {

/// @brief Releases a single kernel handle and clears its slot.
/// @param[in] api Resolved OpenCL API table.
/// @param[in,out] kernel Kernel handle slot to release.
/// @throws None (noexcept).
/// @satisfies OCL-003-04
void releaseKernelSlot(const ApiTable& api, ClKernel& kernel) noexcept
{
    if ((kernel != nullptr) && api.releaseKernel) {
        (void)api.releaseKernel(kernel);
        kernel = nullptr;
    }
}

/// @brief Creates one kernel from `program` and stores it in `out`.
/// @param[in] api Resolved OpenCL API table.
/// @param[in] program Compiled OpenCL program handle.
/// @param[in] name Exported OpenCL C kernel name.
/// @param[out] out Destination kernel slot.
/// @return `true` when kernel creation succeeds.
/// @throws None (noexcept).
/// @satisfies OCL-003-04
[[nodiscard]] bool createKernelSlot(const ApiTable& api, ClProgram program, const char* name, ClKernel& out) noexcept
{
    ClInt kErr = clSuccess;
    out        = api.createKernel(program, name, &kErr);
    return (kErr == clSuccess) && (out != nullptr);
}

/// @brief Replaces `target` with a profile-specific override kernel from `program`.
/// @param[in] api Resolved OpenCL API table.
/// @param[in] program Compiled OpenCL program handle.
/// @param[in] name Exported OpenCL C override kernel name.
/// @param[in,out] target Existing kernel slot to replace.
/// @return `true` when override kernel creation succeeds.
/// @throws None (noexcept).
/// @satisfies OCL-003-04
[[nodiscard]] bool overrideKernelSlot(
    const ApiTable& api, ClProgram program, const char* name, ClKernel& target) noexcept
{
    ClInt kErr = clSuccess;
    ClKernel k = api.createKernel(program, name, &kErr);
    if ((kErr != clSuccess) || !(k != nullptr))
        return false;
    releaseKernelSlot(api, target);
    target = k;
    return true;
}

} // namespace

std::expected<void, compute::ErrorCode> OpenCLBackend::buildProgram(std::string_view activeProfile)
{
    const ApiTable& api                         = m_lib.api();
    const std::vector<std::string_view> sources = kernelSourcesForProfile(activeProfile);
    std::vector<const char*> srcPtrs;
    std::vector<std::size_t> srcLens;
    srcPtrs.reserve(sources.size());
    srcLens.reserve(sources.size());
    for (const std::string_view s : sources) {
        srcPtrs.push_back(s.data());
        srcLens.push_back(s.size());
    }
    ClInt err = clSuccess;
    m_program = api.createProgramWithSource(
        m_context, static_cast<ClUInt>(srcPtrs.size()), srcPtrs.data(), srcLens.data(), &err);
    if ((err != clSuccess) || !(m_program != nullptr))
        return std::unexpected(compute::ErrorCode::BackendFailure);

    const ClInt buildErr
        = api.buildProgram(m_program, 1, &m_device, "-cl-mad-enable -cl-no-signed-zeros", nullptr, nullptr);
    std::size_t logSize = 0;
    if ((api.getProgramBuildInfo(m_program, m_device, clProgramBuildLog, 0, nullptr, &logSize) == clSuccess)
        && (logSize > 0)) {
        m_buildLog.resize(logSize, '\0');
        (void)api.getProgramBuildInfo(m_program, m_device, clProgramBuildLog, logSize, m_buildLog.data(), nullptr);
        while (!m_buildLog.empty() && (m_buildLog.back() == '\0'))
            m_buildLog.pop_back();
    }
    if (buildErr != clSuccess)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return {};
}

std::expected<void, compute::ErrorCode> OpenCLBackend::initKernels(std::string_view activeProfile) noexcept
{
    const ApiTable& api = m_lib.api();
    for (const detail::KernelBinding& b : detail::KernelRegistry::kGenericBindings) {
        if (!createKernelSlot(api, m_program, b.name, this->*(b.slot)))
            return std::unexpected(compute::ErrorCode::BackendFailure);
    }
    if (activeProfile != "amd/gfx1200")
        return {};
    for (const detail::KernelBinding& b : detail::KernelRegistry::kGfx1200Overrides) {
        if (!overrideKernelSlot(api, m_program, b.name, this->*(b.slot)))
            return std::unexpected(compute::ErrorCode::BackendFailure);
    }
    for (const detail::KernelBinding& b : detail::KernelRegistry::kGfx1200Extras) {
        if (!createKernelSlot(api, m_program, b.name, this->*(b.slot)))
            return std::unexpected(compute::ErrorCode::BackendFailure);
    }
    m_matVecF16Wave32         = true;
    m_hcUpCombineWave32       = true;
    m_matVecQ80TwoRow         = true;
    m_matVecF32Wave32         = true;
    m_moeMatVecQ6KTwoRow      = true;
    m_headRmsNormSigMulWave32 = true;
    m_qSplitNormRopeWave32    = true;
    m_moeIqSub4FourRow        = true;
    return {};
}

void OpenCLBackend::releaseKernels() noexcept
{
    const ApiTable& api = m_lib.api();
    for (const detail::KernelBinding& b : detail::KernelRegistry::kGenericBindings)
        releaseKernelSlot(api, this->*(b.slot));
    for (const detail::KernelBinding& b : detail::KernelRegistry::kGfx1200Extras)
        releaseKernelSlot(api, this->*(b.slot));
}

std::expected<ClMem, compute::ErrorCode> OpenCLBackend::requireBuffer(
    compute::BufferId id, std::size_t requiredBytes) const noexcept
{
    const BufferEntry* entry = findBuffer(id);
    if (!(entry != nullptr))
        return std::unexpected(compute::ErrorCode::InvalidBuffer);
    if (entry->byteSize < requiredBytes)
        return std::unexpected(compute::ErrorCode::OutOfBounds);
    return entry->handle;
}

std::expected<void, compute::ErrorCode> OpenCLBackend::requireBuffers(
    std::initializer_list<detail::BufferSpec> specs) const noexcept
{
    for (const detail::BufferSpec& spec : specs) {
        const std::expected<ClMem, compute::ErrorCode> buf = requireBuffer(spec.id, spec.requiredBytes);
        if (!buf)
            return std::unexpected(buf.error());
        *spec.out = *buf;
    }
    return {};
}

std::expected<void, compute::ErrorCode> OpenCLBackend::launch1D(
    ClKernel kernel, std::size_t globalWorkSize) const noexcept
{
    if (globalWorkSize == 0)
        return {};
    const ApiTable& api = m_lib.api();
    if (api.enqueueNDRangeKernel(m_queue, kernel, 1, nullptr, &globalWorkSize, nullptr, 0, nullptr, nullptr)
        != clSuccess)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return {};
}

std::expected<void, compute::ErrorCode> OpenCLBackend::launch1DWithLocal(
    ClKernel kernel, std::size_t globalWorkSize, std::size_t localWorkSize) const noexcept
{
    if (globalWorkSize == 0)
        return {};
    const ApiTable& api = m_lib.api();
    if (api.enqueueNDRangeKernel(m_queue, kernel, 1, nullptr, &globalWorkSize, &localWorkSize, 0, nullptr, nullptr)
        != clSuccess)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return {};
}

std::expected<void, compute::ErrorCode> OpenCLBackend::launch2DWithLocal(
    ClKernel kernel, std::size_t global0, std::size_t global1, std::size_t local0, std::size_t local1) const noexcept
{
    if ((global0 == 0) || (global1 == 0))
        return {};
    const std::size_t global[2] { global0, global1 };
    const std::size_t local[2] { local0, local1 };
    const ApiTable& api = m_lib.api();
    if (api.enqueueNDRangeKernel(m_queue, kernel, 2, nullptr, global, local, 0, nullptr, nullptr) != clSuccess)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return {};
}

} // namespace opencl
