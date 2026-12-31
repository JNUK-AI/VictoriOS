#pragma once

#include "compute/BackendTypes.hpp"

#include <cstddef>
#include <span>

namespace compute {

/// @brief Parameter bundle for `CopyBufferAsyncOnTransferQueueParams` operations.
/// @satisfies COMP-001-02
struct CopyBufferAsyncOnTransferQueueParams {
    BufferId dst {}; ///< Parameter `dst`.
    BufferId src {}; ///< Parameter `src`.
    std::size_t dstOffset {}; ///< Parameter `dstOffset`.
    std::size_t srcOffset {}; ///< Parameter `srcOffset`.
    std::size_t byteSize {}; ///< Parameter `byteSize`.
    FenceId waitComputeFence { invalidFenceId }; ///< Parameter `waitComputeFence`.
};

/// @brief Parameter bundle for `RopeParams` operations.
/// @satisfies COMP-001-02
struct RopeParams {
    BufferId dst {}; ///< Parameter `dst`.
    BufferId src {}; ///< Parameter `src`.
    std::size_t numHeads {}; ///< Parameter `numHeads`.
    std::size_t headDim {}; ///< Parameter `headDim`.
    std::size_t position {}; ///< Parameter `position`.
    float thetaBase {}; ///< Parameter `thetaBase`.
    std::size_t rotaryDim { 0 }; ///< Parameter `rotaryDim`.
};

/// @brief Parameter bundle for `MatMatParams` operations.
/// @satisfies COMP-001-02
struct MatMatParams {
    BufferId dst {}; ///< Parameter `dst`.
    BufferId weights {}; ///< Parameter `weights`.
    BufferId mat {}; ///< Parameter `mat`.
    std::size_t rows {}; ///< Parameter `rows`.
    std::size_t cols {}; ///< Parameter `cols`.
    std::size_t batch {}; ///< Parameter `batch`.
};

/// @brief Parameter bundle for `PleNormGateParams` operations.
/// @satisfies COMP-001-02
struct PleNormGateParams {
    BufferId dstGated {}; ///< Parameter `dstGated`.
    BufferId resHcQuery {}; ///< Parameter `resHcQuery`.
    BufferId keyBuf {}; ///< Parameter `keyBuf`.
    BufferId valBuf {}; ///< Parameter `valBuf`.
    BufferId keyNorm {}; ///< Parameter `keyNorm`.
    BufferId queryNorm {}; ///< Parameter `queryNorm`.
    std::size_t hcCount {}; ///< Parameter `hcCount`.
    std::size_t hiddenDim {}; ///< Parameter `hiddenDim`.
    std::size_t batch {}; ///< Parameter `batch`.
    float eps {}; ///< Parameter `eps`.
};

/// @brief Parameter bundle for `PleCircularConv1dAddParams` operations.
/// @satisfies COMP-001-02
struct PleCircularConv1dAddParams {
    BufferId resHc {}; ///< Parameter `resHc`.
    BufferId gatedVal {}; ///< Parameter `gatedVal`.
    BufferId convIn {}; ///< Parameter `convIn`.
    BufferId convRing {}; ///< Parameter `convRing`.
    BufferId convWeights {}; ///< Parameter `convWeights`.
    std::size_t hcDim {}; ///< Parameter `hcDim`.
    std::size_t historyLen {}; ///< Parameter `historyLen`.
    std::size_t ringHead {}; ///< Parameter `ringHead`.
    std::size_t kernelSize {}; ///< Parameter `kernelSize`.
    std::size_t dilation {}; ///< Parameter `dilation`.
    std::size_t batch {}; ///< Parameter `batch`.
};

/// @brief Parameter bundle for `HcUpCombineParams` operations.
/// @satisfies COMP-001-02
struct HcUpCombineParams {
    BufferId dst {}; ///< Parameter `dst`.
    BufferId resHc {}; ///< Parameter `resHc`.
    BufferId upWeightsF16 {}; ///< Parameter `upWeightsF16`.
    BufferId loAct {}; ///< Parameter `loAct`.
    std::size_t hcCount {}; ///< Parameter `hcCount`.
    std::size_t hiddenDim {}; ///< Parameter `hiddenDim`.
    std::size_t loDim {}; ///< Parameter `loDim`.
    std::size_t loStride {}; ///< Parameter `loStride`.
    std::size_t batch {}; ///< Parameter `batch`.
    bool activateLoInPlace { false }; ///< Parameter `activateLoInPlace`.
};

/// @brief Parameter bundle for `HcUpCombineQ80Params` operations.
/// @satisfies COMP-001-02
struct HcUpCombineQ80Params {
    BufferId dst {}; ///< Parameter `dst`.
    BufferId resHc {}; ///< Parameter `resHc`.
    BufferId upWeightsQ80 {}; ///< Parameter `upWeightsQ80`.
    BufferId loInjectInOut {}; ///< Parameter `loInjectInOut`.
    std::size_t hcCount {}; ///< Parameter `hcCount`.
    std::size_t hiddenDim {}; ///< Parameter `hiddenDim`.
    std::size_t loDim {}; ///< Parameter `loDim`.
    std::size_t batch { 1 }; ///< Parameter `batch`.
};

/// @brief Parameter bundle for `Dflash2DynamicConvParams` operations.
/// @satisfies COMP-001-02
struct Dflash2DynamicConvParams {
    BufferId dst {}; ///< Parameter `dst`.
    BufferId hidden {}; ///< Parameter `hidden`.
    BufferId dynamicCoeffs {}; ///< Parameter `dynamicCoeffs`.
    BufferId baseWeights {}; ///< Parameter `baseWeights`.
    std::size_t hiddenDim {}; ///< Parameter `hiddenDim`.
    std::size_t blockSize {}; ///< Parameter `blockSize`.
    std::size_t kernelSize {}; ///< Parameter `kernelSize`.
    std::size_t groupSize {}; ///< Parameter `groupSize`.
    std::size_t side {}; ///< Parameter `side`.
};

/// @brief Parameter bundle for `GatedDeltaNetStepParams` operations.
/// @satisfies COMP-001-02
struct GatedDeltaNetStepParams {
    BufferId out {}; ///< Parameter `out`.
    BufferId stateBuf {}; ///< Parameter `stateBuf`.
    BufferId q {}; ///< Parameter `q`.
    BufferId k {}; ///< Parameter `k`.
    BufferId v {}; ///< Parameter `v`.
    BufferId decay {}; ///< Parameter `decay`.
    BufferId beta {}; ///< Parameter `beta`.
    std::size_t numHeads {}; ///< Parameter `numHeads`.
    std::size_t headDim {}; ///< Parameter `headDim`.
};

/// @brief Parameter bundle for `GqaAttentionParams` operations.
/// @satisfies COMP-001-02
struct GqaAttentionParams {
    BufferId out {}; ///< Parameter `out`.
    BufferId q {}; ///< Parameter `q`.
    BufferId kCache {}; ///< Parameter `kCache`.
    BufferId vCache {}; ///< Parameter `vCache`.
    std::size_t numQHeads {}; ///< Parameter `numQHeads`.
    std::size_t numKVHeads {}; ///< Parameter `numKVHeads`.
    std::size_t headDim {}; ///< Parameter `headDim`.
    std::size_t seqLen {}; ///< Parameter `seqLen`.
    float scale {}; ///< Parameter `scale`.
    KvCacheType kvType { KvCacheType::F32 }; ///< Parameter `kvType`.
};

/// @brief Parameter bundle for `HeadRmsNormParams` operations.
/// @satisfies COMP-001-11
struct HeadRmsNormParams {
    BufferId dst {}; ///< Parameter `dst`.
    BufferId src {}; ///< Parameter `src`.
    BufferId weight {}; ///< Parameter `weight`.
    std::size_t numHeads {}; ///< Parameter `numHeads`.
    std::size_t headDim {}; ///< Parameter `headDim`.
    float eps {}; ///< Parameter `eps`.
};

/// @brief Parameter bundle for `HeadRmsNormSigmoidMulParams` operations.
/// @satisfies COMP-001-11
struct HeadRmsNormSigmoidMulParams {
    BufferId dst {}; ///< Parameter `dst`.
    BufferId src {}; ///< Parameter `src`.
    BufferId gate {}; ///< Parameter `gate`.
    BufferId weight {}; ///< Parameter `weight`.
    std::size_t numHeads {}; ///< Parameter `numHeads`.
    std::size_t headDim {}; ///< Parameter `headDim`.
    float eps {}; ///< Parameter `eps`.
    std::size_t gateOffset { 0 }; ///< Parameter `gateOffset`.
    std::size_t gateRowStride { 0 }; ///< Optional per-token row stride in `gate` (`0` = contiguous).
    std::size_t headsPerToken { 0 }; ///< Heads per token when `gateRowStride > 0`.
};

/// @brief Parameter bundle for `KvCacheAppendParams` operations.
/// @satisfies COMP-001-11
struct KvCacheAppendParams {
    BufferId kCache {}; ///< Parameter `kCache`.
    BufferId vCache {}; ///< Parameter `vCache`.
    BufferId kSrc {}; ///< Parameter `kSrc`.
    BufferId vSrc {}; ///< Parameter `vSrc`.
    std::size_t position {}; ///< Parameter `position`.
    std::size_t kvDim {}; ///< Parameter `kvDim`.
    KvCacheType kvType { KvCacheType::F32 }; ///< Parameter `kvType`.
};

/// @brief Parameter bundle for `CausalConv1dSiluParams` operations.
/// @satisfies COMP-001-11
struct CausalConv1dSiluParams {
    BufferId out {}; ///< Parameter `out`.
    BufferId convState {}; ///< Parameter `convState`.
    BufferId input {}; ///< Parameter `input`.
    BufferId weights {}; ///< Parameter `weights`.
    std::size_t convDim {}; ///< Parameter `convDim`.
    std::size_t kernelSize {}; ///< Parameter `kernelSize`.
};

/// @brief Parameter bundle for `DeltaNetPrepareParams` operations.
/// @satisfies COMP-001-11
struct DeltaNetPrepareParams {
    BufferId qOut {}; ///< Parameter `qOut`.
    BufferId kOut {}; ///< Parameter `kOut`.
    BufferId vOut {}; ///< Parameter `vOut`.
    BufferId decayOut {}; ///< Parameter `decayOut`.
    BufferId betaOut {}; ///< Parameter `betaOut`.
    BufferId convQkv {}; ///< Parameter `convQkv`.
    BufferId alphaRaw {}; ///< Parameter `alphaRaw`.
    BufferId betaRaw {}; ///< Parameter `betaRaw`.
    BufferId dtBias {}; ///< Parameter `dtBias`.
    BufferId ssmA {}; ///< Parameter `ssmA`.
    std::size_t numKHeads {}; ///< Parameter `numKHeads`.
    std::size_t numVHeads {}; ///< Parameter `numVHeads`.
    std::size_t stateDim {}; ///< Parameter `stateDim`.
    float eps {}; ///< Parameter `eps`.
    std::size_t alphaOffset { 0 }; ///< Parameter `alphaOffset`.
};

/// @brief Parameter bundle for `GatedRmsNormSiluParams` operations.
/// @satisfies COMP-001-11
struct GatedRmsNormSiluParams {
    BufferId dst {}; ///< Parameter `dst`.
    BufferId src {}; ///< Parameter `src`.
    BufferId weight {}; ///< Parameter `weight`.
    BufferId gate {}; ///< Parameter `gate`.
    std::size_t numHeads {}; ///< Parameter `numHeads`.
    std::size_t headDim {}; ///< Parameter `headDim`.
    float eps {}; ///< Parameter `eps`.
};

/// @brief Parameter bundle for `AddRmsNormParams` operations.
/// @satisfies COMP-001-11
struct AddRmsNormParams {
    BufferId normOut {}; ///< Parameter `normOut`.
    BufferId xInOut {}; ///< Parameter `xInOut`.
    BufferId residual {}; ///< Parameter `residual`.
    BufferId weight {}; ///< Parameter `weight`.
    std::size_t count {}; ///< Parameter `count`.
    float eps {}; ///< Parameter `eps`.
};

/// @brief Parameter bundle for `FusedSwiGluParams` operations.
/// @satisfies COMP-001-11
struct FusedSwiGluParams {
    BufferId dst {}; ///< Parameter `dst`.
    BufferId gateWeights {}; ///< Parameter `gateWeights`.
    BufferId upWeights {}; ///< Parameter `upWeights`.
    BufferId vec {}; ///< Parameter `vec`.
    std::size_t rows {}; ///< Parameter `rows`.
    std::size_t cols {}; ///< Parameter `cols`.
};

/// @brief Parameter bundle for `FilterLogitsAboveParams` operations.
/// @satisfies COMP-001-11
struct FilterLogitsAboveParams {
    BufferId outVals {}; ///< Parameter `outVals`.
    BufferId outIds {}; ///< Parameter `outIds`.
    BufferId outCount {}; ///< Parameter `outCount`.
    BufferId x {}; ///< Parameter `x`.
    BufferId maxValBuf {}; ///< Parameter `maxValBuf`.
    std::size_t count {}; ///< Parameter `count`.
    float margin {}; ///< Parameter `margin`.
    std::size_t maxOut {}; ///< Parameter `maxOut`.
};

/// @brief Parameter bundle for `ApplyTokenPenaltiesParams` operations.
/// @satisfies COMP-001-11
struct ApplyTokenPenaltiesParams {
    BufferId logits {}; ///< Parameter `logits`.
    std::size_t vocabCount {}; ///< Parameter `vocabCount`.
    BufferId seenIds {}; ///< Parameter `seenIds`.
    std::size_t seenCount {}; ///< Parameter `seenCount`.
    float repetitionPenalty {}; ///< Parameter `repetitionPenalty`.
    float presencePenalty {}; ///< Parameter `presencePenalty`.
    std::size_t tokenOffset { 0 }; ///< Parameter `tokenOffset`.
};

/// @brief Parameter bundle for `EmbeddingBatchParams` operations.
/// @satisfies COMP-001-12
struct EmbeddingBatchParams {
    BufferId dst {}; ///< Parameter `dst`.
    BufferId weights {}; ///< Parameter `weights`.
    BufferId tokenIds {}; ///< Parameter `tokenIds`.
    std::size_t vocabSize {}; ///< Parameter `vocabSize`.
    std::size_t cols {}; ///< Parameter `cols`.
    std::size_t batch {}; ///< Parameter `batch`.
};

/// @brief Parameter bundle for `RmsNormBatchParams` operations.
/// @satisfies COMP-001-12
struct RmsNormBatchParams {
    BufferId dst {}; ///< Parameter `dst`.
    BufferId x {}; ///< Parameter `x`.
    BufferId weight {}; ///< Parameter `weight`.
    std::size_t count {}; ///< Parameter `count`.
    std::size_t batch {}; ///< Parameter `batch`.
    float eps {}; ///< Parameter `eps`.
};

/// @brief Parameter bundle for `AddRmsNormBatchParams` operations.
/// @satisfies COMP-001-12
struct AddRmsNormBatchParams {
    BufferId normOut {}; ///< Parameter `normOut`.
    BufferId xInOut {}; ///< Parameter `xInOut`.
    BufferId residual {}; ///< Parameter `residual`.
    BufferId weight {}; ///< Parameter `weight`.
    std::size_t count {}; ///< Parameter `count`.
    std::size_t batch {}; ///< Parameter `batch`.
    float eps {}; ///< Parameter `eps`.
};

/// @brief Parameter bundle for `RopeBatchParams` operations.
/// @satisfies COMP-001-12
struct RopeBatchParams {
    BufferId dst {}; ///< Parameter `dst`.
    BufferId src {}; ///< Parameter `src`.
    std::size_t numHeads {}; ///< Parameter `numHeads`.
    std::size_t headDim {}; ///< Parameter `headDim`.
    std::size_t posStart {}; ///< Parameter `posStart`.
    float thetaBase {}; ///< Parameter `thetaBase`.
    std::size_t rotaryDim {}; ///< Parameter `rotaryDim`.
    std::size_t batch {}; ///< Parameter `batch`.
};

/// @brief Parameter bundle for `KvCacheAppendBatchParams` operations.
/// @satisfies COMP-001-12
struct KvCacheAppendBatchParams {
    BufferId kCache {}; ///< Parameter `kCache`.
    BufferId vCache {}; ///< Parameter `vCache`.
    BufferId kSrc {}; ///< Parameter `kSrc`.
    BufferId vSrc {}; ///< Parameter `vSrc`.
    std::size_t posStart {}; ///< Parameter `posStart`.
    std::size_t kvDim {}; ///< Parameter `kvDim`.
    std::size_t batch {}; ///< Parameter `batch`.
    KvCacheType kvType { KvCacheType::F32 }; ///< Parameter `kvType`.
};

/// @brief Parameter bundle for `CausalConv1dSiluBatchParams` operations.
/// @satisfies COMP-001-12
struct CausalConv1dSiluBatchParams {
    BufferId out {}; ///< Parameter `out`.
    BufferId convState {}; ///< Parameter `convState`.
    BufferId input {}; ///< Parameter `input`.
    BufferId weights {}; ///< Parameter `weights`.
    std::size_t convDim {}; ///< Parameter `convDim`.
    std::size_t kernelSize {}; ///< Parameter `kernelSize`.
    std::size_t batch {}; ///< Parameter `batch`.
    std::size_t inputStride { 0 }; ///< Optional source row stride in floats (`0` = `convDim`).
    std::size_t inputOffset { 0 }; ///< Optional source column offset in floats.
};

/// @brief Parameter bundle for `DeltaNetPrepareBatchParams` operations.
/// @satisfies COMP-001-12
struct DeltaNetPrepareBatchParams {
    BufferId qOut {}; ///< Parameter `qOut`.
    BufferId kOut {}; ///< Parameter `kOut`.
    BufferId vOut {}; ///< Parameter `vOut`.
    BufferId decayOut {}; ///< Parameter `decayOut`.
    BufferId betaOut {}; ///< Parameter `betaOut`.
    BufferId convQkv {}; ///< Parameter `convQkv`.
    BufferId alphaRaw {}; ///< Parameter `alphaRaw`.
    BufferId betaRaw {}; ///< Parameter `betaRaw`.
    BufferId dtBias {}; ///< Parameter `dtBias`.
    BufferId ssmA {}; ///< Parameter `ssmA`.
    std::size_t numKHeads {}; ///< Parameter `numKHeads`.
    std::size_t numVHeads {}; ///< Parameter `numVHeads`.
    std::size_t stateDim {}; ///< Parameter `stateDim`.
    float eps {}; ///< Parameter `eps`.
    std::size_t batch {}; ///< Parameter `batch`.
    std::size_t betaAlphaStride { 0 }; ///< Optional per-token stride in `alphaRaw`/`betaRaw` (`0` = `numVHeads`).
    std::size_t alphaOffset { 0 }; ///< Optional column offset for `alphaRaw`.
    std::size_t betaOffset { 0 }; ///< Optional column offset for `betaRaw`.
};

/// @brief Parameter bundle for `GatedDeltaNetBatchParams` operations.
/// @satisfies COMP-001-12
struct GatedDeltaNetBatchParams {
    BufferId out {}; ///< Parameter `out`.
    BufferId stateBuf {}; ///< Parameter `stateBuf`.
    BufferId q {}; ///< Parameter `q`.
    BufferId k {}; ///< Parameter `k`.
    BufferId v {}; ///< Parameter `v`.
    BufferId decay {}; ///< Parameter `decay`.
    BufferId beta {}; ///< Parameter `beta`.
    std::size_t numHeads {}; ///< Parameter `numHeads`.
    std::size_t headDim {}; ///< Parameter `headDim`.
    std::size_t batch {}; ///< Parameter `batch`.
};

/// @brief Parameter bundle for `CausalConv1dSiluBatchSnapParams` operations.
/// @satisfies COMP-001-12
struct CausalConv1dSiluBatchSnapParams {
    BufferId out {}; ///< Parameter `out`.
    BufferId convState {}; ///< Parameter `convState`.
    BufferId input {}; ///< Parameter `input`.
    BufferId weights {}; ///< Parameter `weights`.
    std::span<const BufferId> snapBuffers {}; ///< Parameter `snapBuffers`.
    std::size_t convDim {}; ///< Parameter `convDim`.
    std::size_t kernelSize {}; ///< Parameter `kernelSize`.
    std::size_t batch {}; ///< Parameter `batch`.
    std::size_t inputStride { 0 }; ///< Optional source row stride in floats (`0` = `convDim`).
    std::size_t inputOffset { 0 }; ///< Optional source column offset in floats.
};

/// @brief Parameter bundle for `GatedDeltaNetBatchSnapParams` operations.
/// @satisfies COMP-001-12
struct GatedDeltaNetBatchSnapParams {
    BufferId out {}; ///< Parameter `out`.
    BufferId stateBuf {}; ///< Parameter `stateBuf`.
    BufferId q {}; ///< Parameter `q`.
    BufferId k {}; ///< Parameter `k`.
    BufferId v {}; ///< Parameter `v`.
    BufferId decay {}; ///< Parameter `decay`.
    BufferId beta {}; ///< Parameter `beta`.
    std::span<const BufferId> snapBuffers {}; ///< Parameter `snapBuffers`.
    std::size_t numHeads {}; ///< Parameter `numHeads`.
    std::size_t headDim {}; ///< Parameter `headDim`.
    std::size_t batch {}; ///< Parameter `batch`.
};

/// @brief Parameter bundle for `GqaAttentionBatchParams` operations.
/// @satisfies COMP-001-13
struct GqaAttentionBatchParams {
    BufferId out {}; ///< Parameter `out`.
    BufferId q {}; ///< Parameter `q`.
    BufferId kCache {}; ///< Parameter `kCache`.
    BufferId vCache {}; ///< Parameter `vCache`.
    std::size_t numQHeads {}; ///< Parameter `numQHeads`.
    std::size_t numKVHeads {}; ///< Parameter `numKVHeads`.
    std::size_t headDim {}; ///< Parameter `headDim`.
    std::size_t posStart {}; ///< Parameter `posStart`.
    std::size_t batch {}; ///< Parameter `batch`.
    float scale {}; ///< Parameter `scale`.
    KvCacheType kvType { KvCacheType::F32 }; ///< Parameter `kvType`.
    bool causal { true }; ///< When `false`, all batch tokens attend to `[0, posStart + batch)`.
};

/// @brief Parameter bundle for `CopyFloatSliceBatchParams` operations.
/// @satisfies COMP-001-13
struct CopyFloatSliceBatchParams {
    BufferId dst {}; ///< Parameter `dst`.
    BufferId src {}; ///< Parameter `src`.
    std::size_t srcStride {}; ///< Parameter `srcStride`.
    std::size_t srcOffset {}; ///< Parameter `srcOffset`.
    std::size_t sliceLen {}; ///< Parameter `sliceLen`.
    std::size_t batch {}; ///< Parameter `batch`.
};

/// @brief Parameter bundle for `GroupedRmsNormParams` operations.
/// @satisfies COMP-001-13
struct GroupedRmsNormParams {
    BufferId dst {}; ///< Parameter `dst`.
    BufferId x {}; ///< Parameter `x`.
    BufferId weight {}; ///< Parameter `weight`.
    std::size_t groups {}; ///< Parameter `groups`.
    std::size_t groupSize {}; ///< Parameter `groupSize`.
    bool weightBroadcast {}; ///< Parameter `weightBroadcast`.
    float eps {}; ///< Parameter `eps`.
    std::size_t weightGroups { 0 }; ///< Parameter `weightGroups`.
};

/// @brief Parameter bundle for `HcCombineStreamsParams` operations.
/// @satisfies COMP-001-13
struct HcCombineStreamsParams {
    BufferId mixedOut {}; ///< Parameter `mixedOut`.
    BufferId xn {}; ///< Parameter `xn`.
    BufferId gate {}; ///< Parameter `gate`.
    std::size_t hcCount {}; ///< Parameter `hcCount`.
    std::size_t hiddenDim {}; ///< Parameter `hiddenDim`.
    std::size_t batch { 1 }; ///< Parameter `batch`.
};

/// @brief Parameter bundle for `HcResidualInjectParams` operations.
/// @satisfies COMP-001-13
struct HcResidualInjectParams {
    BufferId resHc {}; ///< Parameter `resHc`.
    BufferId blockOut {}; ///< Parameter `blockOut`.
    BufferId loInject {}; ///< Parameter `loInject`.
    std::size_t loDim {}; ///< Parameter `loDim`.
    std::size_t hcCount {}; ///< Parameter `hcCount`.
    std::size_t hiddenDim {}; ///< Parameter `hiddenDim`.
    std::size_t batch { 1 }; ///< Parameter `batch`.
};

/// @brief Parameter bundle for `HcResidualInjectAndNormParams` operations.
/// @satisfies COMP-001-13
struct HcResidualInjectAndNormParams {
    BufferId resHc {}; ///< Parameter `resHc`.
    BufferId normOut {}; ///< Parameter `normOut`.
    BufferId blockOut {}; ///< Parameter `blockOut`.
    BufferId loInject {}; ///< Parameter `loInject`.
    BufferId normWeight {}; ///< Parameter `normWeight`.
    std::size_t loDim {}; ///< Parameter `loDim`.
    std::size_t hcCount {}; ///< Parameter `hcCount`.
    std::size_t hiddenDim {}; ///< Parameter `hiddenDim`.
    bool weightBroadcast {}; ///< Parameter `weightBroadcast`.
    float eps {}; ///< Parameter `eps`.
    std::size_t weightGroups { 0 }; ///< Parameter `weightGroups`.
    std::size_t batch { 1 }; ///< Parameter `batch`.
};

/// @brief Parameter bundle for `MoeTopKRouterParams` operations.
/// @satisfies COMP-001-13
struct MoeTopKRouterParams {
    BufferId expertIdsOut {}; ///< Parameter `expertIdsOut`.
    BufferId expertWeightsOut {}; ///< Parameter `expertWeightsOut`.
    BufferId routerLogits {}; ///< Parameter `routerLogits`.
    std::size_t numExperts {}; ///< Parameter `numExperts`.
    std::size_t topK {}; ///< Parameter `topK`.
    std::size_t batch { 1 }; ///< Parameter `batch`.
};

/// @brief Parameter bundle for `MoeMatVecParams` operations.
/// @satisfies COMP-001-13
struct MoeMatVecParams {
    BufferId dst {}; ///< Parameter `dst`.
    BufferId weights {}; ///< Parameter `weights`.
    gguf::TensorType weightType {}; ///< Parameter `weightType`.
    BufferId x {}; ///< Parameter `x`.
    BufferId expertIds {}; ///< Parameter `expertIds`.
    std::size_t rows {}; ///< Parameter `rows`.
    std::size_t cols {}; ///< Parameter `cols`.
    std::size_t activeCount {}; ///< Parameter `activeCount`.
    bool xStrided {}; ///< Parameter `xStrided`.
    std::size_t xGroupSize { 0 }; ///< Parameter `xGroupSize`.
};

/// @brief Parameter bundle for `MoeMatVecTieredParams` operations.
/// @satisfies COMP-001-13
struct MoeMatVecTieredParams {
    BufferId dst {}; ///< Parameter `dst`.
    BufferId weightsVram {}; ///< Parameter `weightsVram`.
    BufferId weightsHost {}; ///< Parameter `weightsHost`.
    BufferId expertRemap {}; ///< Parameter `expertRemap`.
    gguf::TensorType weightType {}; ///< Parameter `weightType`.
    BufferId x {}; ///< Parameter `x`.
    BufferId expertIds {}; ///< Parameter `expertIds`.
    std::size_t rows {}; ///< Parameter `rows`.
    std::size_t cols {}; ///< Parameter `cols`.
    std::size_t activeCount {}; ///< Parameter `activeCount`.
    bool xStrided {}; ///< Parameter `xStrided`.
    std::size_t xGroupSize { 0 }; ///< Parameter `xGroupSize`.
};

/// @brief Parameter bundle for `MoeFusedSwiGluTieredParams` operations.
/// @satisfies COMP-001-13
struct MoeFusedSwiGluTieredParams {
    BufferId dst {}; ///< Parameter `dst`.
    BufferId gateWeightsVram {}; ///< Parameter `gateWeightsVram`.
    BufferId gateWeightsHost {}; ///< Parameter `gateWeightsHost`.
    BufferId upWeightsVram {}; ///< Parameter `upWeightsVram`.
    BufferId upWeightsHost {}; ///< Parameter `upWeightsHost`.
    BufferId expertRemap {}; ///< Parameter `expertRemap`.
    gguf::TensorType weightType {}; ///< Parameter `weightType`.
    BufferId x {}; ///< Parameter `x`.
    BufferId expertIds {}; ///< Parameter `expertIds`.
    std::size_t rows {}; ///< Parameter `rows`.
    std::size_t cols {}; ///< Parameter `cols`.
    std::size_t activeCount {}; ///< Parameter `activeCount`.
    std::size_t topK { 0 }; ///< Parameter `topK`.
};

/// @brief Parameter bundle for `MoeWeightedCombineParams` operations.
/// @satisfies COMP-001-14
struct MoeWeightedCombineParams {
    BufferId dst {}; ///< Parameter `dst`.
    BufferId expertOuts {}; ///< Parameter `expertOuts`.
    BufferId expertWeights {}; ///< Parameter `expertWeights`.
    BufferId sharedOut {}; ///< Parameter `sharedOut`.
    BufferId sharedGateLogit {}; ///< Parameter `sharedGateLogit`.
    std::size_t hiddenDim {}; ///< Parameter `hiddenDim`.
    std::size_t topK {}; ///< Parameter `topK`.
    std::size_t batch { 1 }; ///< Parameter `batch`.
};

/// @brief Parameter bundle for `MoeFusedSwiGluParams` operations.
/// @satisfies COMP-001-14
struct MoeFusedSwiGluParams {
    BufferId dst {}; ///< Parameter `dst`.
    BufferId gateWeights {}; ///< Parameter `gateWeights`.
    BufferId upWeights {}; ///< Parameter `upWeights`.
    gguf::TensorType weightType {}; ///< Parameter `weightType`.
    BufferId x {}; ///< Parameter `x`.
    BufferId expertIds {}; ///< Parameter `expertIds`.
    std::size_t rows {}; ///< Parameter `rows`.
    std::size_t cols {}; ///< Parameter `cols`.
    std::size_t activeCount {}; ///< Parameter `activeCount`.
    std::size_t topK { 0 }; ///< Parameter `topK`.
};

/// @brief Parameter bundle for `MoeGroupedFusedSwiGluParams` operations.
/// @satisfies COMP-001-14
struct MoeGroupedFusedSwiGluParams {
    BufferId dst {}; ///< Parameter `dst`.
    BufferId gateWeights {}; ///< Parameter `gateWeights`.
    BufferId upWeights {}; ///< Parameter `upWeights`.
    gguf::TensorType weightType {}; ///< Parameter `weightType`.
    BufferId x {}; ///< Parameter `x`.
    BufferId expertIds {}; ///< Parameter `expertIds`.
    BufferId expertOffsets {}; ///< Parameter `expertOffsets`.
    BufferId sortedSlots {}; ///< Parameter `sortedSlots`.
    std::size_t rows {}; ///< Parameter `rows`.
    std::size_t cols {}; ///< Parameter `cols`.
    std::size_t numExperts {}; ///< Parameter `numExperts`.
    std::size_t activeCount {}; ///< Parameter `activeCount`.
    std::size_t topK { 0 }; ///< Parameter `topK`.
    BufferId gateWeightsHost { invalidBufferId }; ///< Optional cold host-mapped gate weights.
    BufferId upWeightsHost { invalidBufferId }; ///< Optional cold host-mapped up weights.
    BufferId expertRemap { invalidBufferId }; ///< Optional `int32_t[numExperts]` hot/cold slot remap.
};

/// @brief Parameter bundle for `MoeGroupedMatMulParams` operations.
/// @satisfies COMP-001-14
struct MoeGroupedMatMulParams {
    BufferId dst {}; ///< Parameter `dst`.
    BufferId weights {}; ///< Parameter `weights`.
    gguf::TensorType weightType {}; ///< Parameter `weightType`.
    BufferId x {}; ///< Parameter `x`.
    BufferId expertIds {}; ///< Parameter `expertIds`.
    BufferId expertOffsets {}; ///< Parameter `expertOffsets`.
    BufferId sortedSlots {}; ///< Parameter `sortedSlots`.
    std::size_t rows {}; ///< Parameter `rows`.
    std::size_t cols {}; ///< Parameter `cols`.
    std::size_t numExperts {}; ///< Parameter `numExperts`.
    std::size_t activeCount {}; ///< Parameter `activeCount`.
    std::size_t xGroupSize { 1 }; ///< Parameter `xGroupSize`.
    BufferId weightsHost { invalidBufferId }; ///< Optional cold host-mapped expert weights.
    BufferId expertRemap { invalidBufferId }; ///< Optional `int32_t[numExperts]` hot/cold slot remap.
};

/// @brief Parameter bundle for `HeadRmsNormRopeParams` operations.
/// @satisfies COMP-001-14
struct HeadRmsNormRopeParams {
    BufferId dst {}; ///< Parameter `dst`.
    BufferId src {}; ///< Parameter `src`.
    BufferId weight {}; ///< Parameter `weight`.
    std::size_t numHeads {}; ///< Parameter `numHeads`.
    std::size_t headDim {}; ///< Parameter `headDim`.
    std::size_t posStart {}; ///< Parameter `posStart`.
    float freqBase {}; ///< Parameter `freqBase`.
    std::size_t ropeDim {}; ///< Parameter `ropeDim`.
    std::size_t batch {}; ///< Parameter `batch`.
    float eps {}; ///< Parameter `eps`.
};

/// @brief Parameter bundle for `QSplitNormRopeParams` operations (`REQ-008`, `REQ-019`, `COMP-003`).
/// @satisfies COMP-001-14
struct QSplitNormRopeParams {
    BufferId qOut {}; ///< Normalised and RoPE-rotated query output `[batch, numHeads, headDim]`.
    BufferId qGateOut {}; ///< Gate output `[batch, numHeads, headDim]`.
    BufferId qFull {}; ///< Interleaved input `[batch, numHeads, 2 * headDim]`.
    BufferId qNormWeight {}; ///< Per-head RMSNorm weight `[headDim]`.
    std::size_t numHeads {}; ///< Query head count.
    std::size_t headDim {}; ///< Elements per head.
    std::size_t posStart {}; ///< Starting token position for RoPE.
    float freqBase {}; ///< RoPE frequency base.
    std::size_t rotaryDim {}; ///< Leading rotated dimensions (`0` = full `headDim`).
    std::size_t batch { 1 }; ///< Number of tokens in batch.
    float eps {}; ///< Normalisation stability epsilon.
};

/// @brief Parameter bundle for `KNormRopeKvStoreParams` operations.
/// @satisfies COMP-001-14
struct KNormRopeKvStoreParams {
    BufferId kCache {}; ///< Parameter `kCache`.
    BufferId vCache {}; ///< Parameter `vCache`.
    BufferId kIn {}; ///< Parameter `kIn`.
    BufferId vIn {}; ///< Parameter `vIn`.
    BufferId kNormWeight {}; ///< Parameter `kNormWeight`.
    std::size_t numKVHeads {}; ///< Parameter `numKVHeads`.
    std::size_t headDim {}; ///< Parameter `headDim`.
    std::size_t posStart {}; ///< Parameter `posStart`.
    float freqBase {}; ///< Parameter `freqBase`.
    std::size_t ropeDim {}; ///< Parameter `ropeDim`.
    std::size_t batch {}; ///< Parameter `batch`.
    float eps {}; ///< Parameter `eps`.
    KvCacheType kvType {}; ///< Parameter `kvType`.
};

/// @brief Parameter bundle for `MtpConcatHcParams` operations.
/// @satisfies COMP-001-14
struct MtpConcatHcParams {
    BufferId dst {}; ///< Parameter `dst`.
    BufferId eNorm {}; ///< Parameter `eNorm`.
    BufferId hNorm {}; ///< Parameter `hNorm`.
    std::size_t hcCount {}; ///< Parameter `hcCount`.
    std::size_t hiddenDim {}; ///< Parameter `hiddenDim`.
    std::size_t batch { 1 }; ///< Parameter `batch`.
};

/// @brief Parameter bundle for `QsaAppendAndPoolKeysParams` operations.
/// @satisfies COMP-001-14
struct QsaAppendAndPoolKeysParams {
    BufferId idxKPoolCache {}; ///< Parameter `idxKPoolCache`.
    BufferId idxKRawRing {}; ///< Parameter `idxKRawRing`.
    BufferId kRaw {}; ///< Parameter `kRaw`.
    BufferId kNorm {}; ///< Parameter `kNorm`.
    std::size_t posStart {}; ///< Parameter `posStart`.
    std::size_t batch {}; ///< Parameter `batch`.
    std::size_t idxDim {}; ///< Parameter `idxDim`.
    std::size_t compressRatio {}; ///< Parameter `compressRatio`.
    std::size_t ropePosOffset {}; ///< Parameter `ropePosOffset`.
    float thetaBase {}; ///< Parameter `thetaBase`.
    std::size_t rotaryDim {}; ///< Parameter `rotaryDim`.
    float eps {}; ///< Parameter `eps`.
};

/// @brief Parameter bundle for `QsaScoreAndSelectTopKParams` operations.
/// @satisfies COMP-001-14
struct QsaScoreAndSelectTopKParams {
    BufferId outSelectedIndices {}; ///< Parameter `outSelectedIndices`.
    BufferId outSelectedCounts {}; ///< Parameter `outSelectedCounts`.
    BufferId idxQ {}; ///< Parameter `idxQ`.
    BufferId idxKPoolCache {}; ///< Parameter `idxKPoolCache`.
    std::size_t posStart {}; ///< Parameter `posStart`.
    std::size_t batch {}; ///< Parameter `batch`.
    std::size_t idxHeads {}; ///< Parameter `idxHeads`.
    std::size_t idxDim {}; ///< Parameter `idxDim`.
    std::size_t compressRatio {}; ///< Parameter `compressRatio`.
    std::size_t topK {}; ///< Parameter `topK`.
};

/// @brief Parameter bundle for `GqaAttentionSparseParams` operations.
/// @satisfies COMP-001-15
struct GqaAttentionSparseParams {
    BufferId out {}; ///< Parameter `out`.
    BufferId q {}; ///< Parameter `q`.
    BufferId kCache {}; ///< Parameter `kCache`.
    BufferId vCache {}; ///< Parameter `vCache`.
    BufferId selectedIndices {}; ///< Parameter `selectedIndices`.
    BufferId selectedCount {}; ///< Parameter `selectedCount`.
    std::size_t numQHeads {}; ///< Parameter `numQHeads`.
    std::size_t numKVHeads {}; ///< Parameter `numKVHeads`.
    std::size_t headDim {}; ///< Parameter `headDim`.
    std::size_t maxSelected {}; ///< Parameter `maxSelected`.
    float scale {}; ///< Parameter `scale`.
    KvCacheType kvType { KvCacheType::F32 }; ///< Parameter `kvType`.
};

/// @brief Parameter bundle for `GqaAttentionBatchSparseParams` operations.
/// @satisfies COMP-001-15
struct GqaAttentionBatchSparseParams {
    BufferId out {}; ///< Parameter `out`.
    BufferId q {}; ///< Parameter `q`.
    BufferId kCache {}; ///< Parameter `kCache`.
    BufferId vCache {}; ///< Parameter `vCache`.
    BufferId selectedIndices {}; ///< Parameter `selectedIndices`.
    BufferId selectedCounts {}; ///< Parameter `selectedCounts`.
    std::size_t maxSelected {}; ///< Parameter `maxSelected`.
    std::size_t numQHeads {}; ///< Parameter `numQHeads`.
    std::size_t numKVHeads {}; ///< Parameter `numKVHeads`.
    std::size_t headDim {}; ///< Parameter `headDim`.
    std::size_t batch {}; ///< Parameter `batch`.
    float scale {}; ///< Parameter `scale`.
    KvCacheType kvType { KvCacheType::F32 }; ///< Parameter `kvType`.
};

/// @brief Parameter bundle for batched `argmaxBatch` operations (`REQ-009`, `REQ-021`, `COMP-003`).
/// @satisfies COMP-001-15
struct ArgmaxBatchParams {
    BufferId outVals {}; ///< Output float buffer of length `batch` receiving per-row maximum logits.
    BufferId outIds {}; ///< Output uint32 buffer of length `batch` receiving per-row winning token indices.
    BufferId x {}; ///< Contiguous input logit matrix `[batch, vocabSize]` floats.
    std::size_t vocabSize {}; ///< Number of logits per token row.
    std::size_t batch { 1 }; ///< Number of token rows to reduce.
};

/// @brief Parameter bundle for batched `topKSelectBatch` operations (`REQ-009`, `REQ-021`, `COMP-003`).
/// @satisfies COMP-001-15
struct TopKSelectBatchParams {
    BufferId outVals {}; ///< Output float buffer `[batch, k]` receiving descending top-`k` values per row.
    BufferId outIds {}; ///< Output uint32 buffer `[batch, k]` receiving descending top-`k` indices per row.
    BufferId x {}; ///< Contiguous input logit matrix `[batch, vocabSize]` floats.
    std::size_t vocabSize {}; ///< Number of logits per token row.
    std::size_t k {}; ///< Number of top entries to select per row (`1 <= k <= 256`).
    std::size_t batch { 1 }; ///< Number of token rows to select.
};

/// @brief Parameter bundle for strided `hcStreamMeanStrided` operations (`REQ-021`, `COMP-003`).
/// @satisfies COMP-001-15
struct HcStreamMeanStridedParams {
    BufferId dst {}; ///< Output float buffer `[batch, dstStride]` receiving the stream mean per row.
    BufferId resHc {}; ///< Input Hyper-Connection residual stream buffer `[batch, hcCount, hiddenDim]`.
    std::size_t hcCount {}; ///< Number of Hyper-Connection streams.
    std::size_t hiddenDim {}; ///< Hidden vector dimension per stream.
    std::size_t dstStride {}; ///< Destination row stride in floats (`0` means `hiddenDim`).
    std::size_t dstOffset {}; ///< Starting column offset inside each destination row.
    std::size_t batch { 1 }; ///< Number of tokens in the batch.
};

} // namespace compute
