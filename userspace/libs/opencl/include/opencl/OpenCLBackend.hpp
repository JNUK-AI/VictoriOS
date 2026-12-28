#pragma once

#include "compute/Backend.hpp"
#include "opencl/Loader.hpp"
#include "opencl/OpenCLDeviceTypes.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace opencl {

/// @brief Dynamic `dlopen` OpenCL 1.2/3.0 implementation of `compute::Backend` (`REQ-007`..`REQ-011`).
/// @details Compiles modular OpenCL C 1.2 kernels at runtime via `kernelSourcesForProfile()` -
///          combining `generic/`, `generic/qwen/qwen35/`, and hardware-specific overrides such as
///          `amd/gfx1200/RDNA4.cl` (`OCL-005`). Targets AMD `gfx1200`, Polaris, NVIDIA Kepler, and
///          NVIDIA Maxwell without any link-time SDK. Enqueues kernels asynchronously on an in-order
///          command queue and synchronises on blocking host downloads, buffer frees, and destruction.
///          Releases all device buffers, kernels, program, command queue, context, and library handle
///          deterministically on destruction (`ClosedReleasesAllInv`, `OCL-003`).
/// @satisfies OCL-003-01
class OpenCLBackend final : public compute::Backend, private OpenCLDeviceState {
public:
    /// @brief Loads OpenCL via `dlopen`, selects a device, detects its kernel profile, and compiles kernels.
    /// @param[in] selection Optional device selection, library path, and kernel profile configuration.
    /// @return Owned `OpenCLBackend` on success, or `compute::ErrorCode` (`NotSupported` / `BackendFailure`).
    /// @throws std::bad_alloc when internal strings or maps fail to allocate.
    [[nodiscard]] static std::expected<std::unique_ptr<OpenCLBackend>, compute::ErrorCode> create(
        const DeviceSelection& selection = {});

    /// @brief Counts available OpenCL devices matching `selection` without creating contexts (`REQ-008`, `OCL-001`).
    /// @details Uses `clDeviceTypeGpu` when `selection.preferGpu` is set, falling back to `clDeviceTypeAll`
    ///          when no GPU devices are present. Returns `0` when the OpenCL ICD fails to load or on error.
    /// @param[in] selection Device selection hints (`preferGpu` and optional `libraryPath`).
    /// @return Number of enumerated OpenCL devices (`0` when unavailable).
    /// @throws None (noexcept).
    [[nodiscard]] static std::size_t enumerateDeviceCount(const DeviceSelection& selection = {}) noexcept;

    /// @brief Releases all live buffers, kernels, program, queue, context, and `dlopen` handle (`OCL-003`).
    /// @throws None (noexcept).
    ~OpenCLBackend() noexcept override;

    /// @brief Deleted copy constructor (backend owns unique OpenCL context and buffers).
    OpenCLBackend(const OpenCLBackend&) = delete;
    /// @brief Deleted copy assignment operator (backend owns unique OpenCL context and buffers).
    OpenCLBackend& operator=(const OpenCLBackend&) = delete;
    /// @brief Deleted move constructor (backend owns pinned OpenCL handles).
    OpenCLBackend(OpenCLBackend&&) = delete;
    /// @brief Deleted move assignment operator (backend owns pinned OpenCL handles).
    OpenCLBackend& operator=(OpenCLBackend&&) = delete;

    /// @copydoc compute::Backend::info
    [[nodiscard]] const compute::BackendInfo& info() const noexcept override
    {
        return m_info;
    }

    /// @copydoc compute::Backend::deviceGlobalMemBytes
    [[nodiscard]] std::size_t deviceGlobalMemBytes() const noexcept override
    {
        return m_globalMemBytes;
    }

    /// @copydoc compute::Backend::deviceTopology
    [[nodiscard]] compute::DeviceTopologyInfo deviceTopology() const noexcept override;

    /// @brief Returns the count of currently live device buffers (leak check helper).
    /// @return Number of live `cl_mem` allocations.
    /// @throws None (noexcept).
    [[nodiscard]] std::size_t liveBufferCount() const noexcept
    {
        return m_liveBuffers;
    }

    /// @brief Returns the OpenCL compiler build log captured during initialisation.
    /// @return Build log view (empty on clean build).
    /// @throws None (noexcept).
    [[nodiscard]] std::string_view buildLog() const noexcept
    {
        return m_buildLog;
    }

    /// @copydoc compute::Backend::allocate
    [[nodiscard]] std::expected<compute::BufferId, compute::ErrorCode> allocate(std::size_t byteSize) override;

    /// @copydoc compute::Backend::allocateTiered
    [[nodiscard]] std::expected<compute::BufferId, compute::ErrorCode> allocateTiered(
        std::size_t byteSize, compute::MemoryTier tier, bool readOnly = false) override;

    /// @copydoc compute::Backend::free
    // misra-cpp23-exempt: MISRA-M23-004 (std-expected) - virtual buffer free method returns std::expected
    [[nodiscard]] std::expected<void, compute::ErrorCode> free(compute::BufferId id) noexcept override;

    /// @copydoc compute::Backend::bufferSize
    [[nodiscard]] std::expected<std::size_t, compute::ErrorCode> bufferSize(
        compute::BufferId id) const noexcept override;

    /// @copydoc compute::Backend::copyBufferAsyncOnTransferQueue
    [[nodiscard]] std::expected<compute::FenceId, compute::ErrorCode> copyBufferAsyncOnTransferQueue(
        const compute::CopyBufferAsyncOnTransferQueueParams& params) noexcept override;

    /// @copydoc compute::Backend::enqueueComputeWait
    [[nodiscard]] std::expected<void, compute::ErrorCode> enqueueComputeWait(
        compute::FenceId transferFence) noexcept override;

    /// @copydoc compute::Backend::recordComputeFence
    [[nodiscard]] std::expected<compute::FenceId, compute::ErrorCode> recordComputeFence() noexcept override;

    /// @copydoc compute::Backend::waitFence
    [[nodiscard]] std::expected<void, compute::ErrorCode> waitFence(compute::FenceId fence) noexcept override;

    /// @copydoc compute::Backend::releaseFence
    void releaseFence(compute::FenceId fence) noexcept override;

    /// @copydoc compute::Backend::upload
    [[nodiscard]] std::expected<void, compute::ErrorCode> upload(
        compute::BufferId dst, std::span<const std::byte> src, std::size_t dstOffset = 0) noexcept override;

    /// @copydoc compute::Backend::uploadStaged
    [[nodiscard]] std::expected<void, compute::ErrorCode> uploadStaged(
        compute::BufferId dst, std::span<const std::byte> src) noexcept override;

    /// @copydoc compute::Backend::uploadAsync
    [[nodiscard]] std::expected<void, compute::ErrorCode> uploadAsync(
        compute::BufferId dst, std::span<const std::byte> src, std::size_t dstOffset = 0) noexcept override;

    /// @copydoc compute::Backend::download
    [[nodiscard]] std::expected<void, compute::ErrorCode> download(
        compute::BufferId src, std::span<std::byte> dst, std::size_t srcOffset = 0) const noexcept override;

    /// @copydoc compute::Backend::add
    [[nodiscard]] std::expected<void, compute::ErrorCode> add(
        compute::BufferId dst, compute::BufferId a, compute::BufferId b, std::size_t count) noexcept override;

    /// @copydoc compute::Backend::rmsNorm
    [[nodiscard]] std::expected<void, compute::ErrorCode> rmsNorm(compute::BufferId dst, compute::BufferId x,
        compute::BufferId weight, std::size_t count, float eps) noexcept override;

    /// @copydoc compute::Backend::siluMul
    [[nodiscard]] std::expected<void, compute::ErrorCode> siluMul(
        compute::BufferId dst, compute::BufferId gate, compute::BufferId up, std::size_t count) noexcept override;

    /// @copydoc compute::Backend::softmax
    [[nodiscard]] std::expected<void, compute::ErrorCode> softmax(
        compute::BufferId dst, compute::BufferId x, std::size_t count) noexcept override;

    /// @copydoc compute::Backend::rope
    [[nodiscard]] std::expected<void, compute::ErrorCode> rope(const compute::RopeParams& params) noexcept override;

    /// @copydoc compute::Backend::matVecF16
    [[nodiscard]] std::expected<void, compute::ErrorCode> matVecF16(compute::BufferId dst, compute::BufferId f16Weights,
        compute::BufferId vec, std::size_t rows, std::size_t cols) noexcept override;

    /// @copydoc compute::Backend::matMatF16
    [[nodiscard]] std::expected<void, compute::ErrorCode> matMatF16(
        const compute::MatMatParams& params) noexcept override;

    /// @copydoc compute::Backend::pleNormGate
    [[nodiscard]] std::expected<void, compute::ErrorCode> pleNormGate(
        const compute::PleNormGateParams& params) noexcept override;

    /// @copydoc compute::Backend::pleCircularConv1dAdd
    [[nodiscard]] std::expected<void, compute::ErrorCode> pleCircularConv1dAdd(
        const compute::PleCircularConv1dAddParams& params) noexcept override;

    /// @copydoc compute::Backend::hcUpCombine
    [[nodiscard]] std::expected<void, compute::ErrorCode> hcUpCombine(
        const compute::HcUpCombineParams& params) noexcept override;

    /// @copydoc compute::Backend::hcUpCombineQ80
    [[nodiscard]] std::expected<void, compute::ErrorCode> hcUpCombineQ80(
        const compute::HcUpCombineQ80Params& params) noexcept override;

    /// @copydoc compute::Backend::hcStreamMean
    [[nodiscard]] std::expected<void, compute::ErrorCode> hcStreamMean(compute::BufferId dst, compute::BufferId resHc,
        std::size_t hcCount, std::size_t hiddenDim, std::size_t batch) noexcept override;

    /// @copydoc compute::Backend::hcStreamMeanStrided
    [[nodiscard]] std::expected<void, compute::ErrorCode> hcStreamMeanStrided(
        const compute::HcStreamMeanStridedParams& params) noexcept override;

    /// @copydoc compute::Backend::dflash2DynamicConv
    [[nodiscard]] std::expected<void, compute::ErrorCode> dflash2DynamicConv(
        const compute::Dflash2DynamicConvParams& params) noexcept override;

    /// @copydoc compute::Backend::matVecF32
    [[nodiscard]] std::expected<void, compute::ErrorCode> matVecF32(compute::BufferId dst, compute::BufferId weights,
        compute::BufferId vec, std::size_t rows, std::size_t cols) noexcept override;

    /// @copydoc compute::Backend::matVecQ4K
    [[nodiscard]] std::expected<void, compute::ErrorCode> matVecQ4K(compute::BufferId dst, compute::BufferId q4kWeights,
        compute::BufferId vec, std::size_t rows, std::size_t cols) noexcept override;

    /// @copydoc compute::Backend::matVecQ5K
    [[nodiscard]] std::expected<void, compute::ErrorCode> matVecQ5K(compute::BufferId dst, compute::BufferId q5kWeights,
        compute::BufferId vec, std::size_t rows, std::size_t cols) noexcept override;

    /// @copydoc compute::Backend::matVecQ6K
    [[nodiscard]] std::expected<void, compute::ErrorCode> matVecQ6K(compute::BufferId dst, compute::BufferId q6kWeights,
        compute::BufferId vec, std::size_t rows, std::size_t cols) noexcept override;

    /// @copydoc compute::Backend::matVecIQ4XS
    [[nodiscard]] std::expected<void, compute::ErrorCode> matVecIQ4XS(compute::BufferId dst,
        compute::BufferId iq4xsWeights, compute::BufferId vec, std::size_t rows, std::size_t cols) noexcept override;

    /// @copydoc compute::Backend::gatedDeltaNetStep
    [[nodiscard]] std::expected<void, compute::ErrorCode> gatedDeltaNetStep(
        const compute::GatedDeltaNetStepParams& params) noexcept override;

    /// @copydoc compute::Backend::gqaAttention
    [[nodiscard]] std::expected<void, compute::ErrorCode> gqaAttention(
        const compute::GqaAttentionParams& params) override;

    /// @copydoc compute::Backend::splitInterleaved
    [[nodiscard]] std::expected<void, compute::ErrorCode> splitInterleaved(compute::BufferId firstOut,
        compute::BufferId secondOut, compute::BufferId src, std::size_t numGroups,
        std::size_t halfWidth) noexcept override;

    /// @copydoc compute::Backend::headRmsNorm
    [[nodiscard]] std::expected<void, compute::ErrorCode> headRmsNorm(
        const compute::HeadRmsNormParams& params) noexcept override;

    /// @copydoc compute::Backend::headRmsNormSigmoidMul
    [[nodiscard]] std::expected<void, compute::ErrorCode> headRmsNormSigmoidMul(
        const compute::HeadRmsNormSigmoidMulParams& params) noexcept override;

    /// @copydoc compute::Backend::sigmoidMul
    [[nodiscard]] std::expected<void, compute::ErrorCode> sigmoidMul(
        compute::BufferId dst, compute::BufferId a, compute::BufferId gate, std::size_t count) noexcept override;

    /// @copydoc compute::Backend::kvCacheAppend
    [[nodiscard]] std::expected<void, compute::ErrorCode> kvCacheAppend(
        const compute::KvCacheAppendParams& params) noexcept override;

    /// @copydoc compute::Backend::causalConv1dSilu
    [[nodiscard]] std::expected<void, compute::ErrorCode> causalConv1dSilu(
        const compute::CausalConv1dSiluParams& params) noexcept override;

    /// @copydoc compute::Backend::deltaNetPrepare
    [[nodiscard]] std::expected<void, compute::ErrorCode> deltaNetPrepare(
        const compute::DeltaNetPrepareParams& params) noexcept override;

    /// @copydoc compute::Backend::gatedRmsNormSilu
    [[nodiscard]] std::expected<void, compute::ErrorCode> gatedRmsNormSilu(
        const compute::GatedRmsNormSiluParams& params) noexcept override;

    /// @copydoc compute::Backend::addRmsNorm
    [[nodiscard]] std::expected<void, compute::ErrorCode> addRmsNorm(
        const compute::AddRmsNormParams& params) noexcept override;

    /// @copydoc compute::Backend::fusedSwiGluQ4K
    [[nodiscard]] std::expected<void, compute::ErrorCode> fusedSwiGluQ4K(
        const compute::FusedSwiGluParams& params) noexcept override;

    /// @copydoc compute::Backend::fusedSwiGluQ5K
    [[nodiscard]] std::expected<void, compute::ErrorCode> fusedSwiGluQ5K(
        const compute::FusedSwiGluParams& params) noexcept override;

    /// @copydoc compute::Backend::fusedSwiGluQ6K
    [[nodiscard]] std::expected<void, compute::ErrorCode> fusedSwiGluQ6K(
        const compute::FusedSwiGluParams& params) noexcept override;

    /// @copydoc compute::Backend::fusedSwiGluQ80
    [[nodiscard]] std::expected<void, compute::ErrorCode> fusedSwiGluQ80(
        const compute::FusedSwiGluParams& params) noexcept override;

    /// @copydoc compute::Backend::embeddingLookupF32
    [[nodiscard]] std::expected<void, compute::ErrorCode> embeddingLookupF32(compute::BufferId dst,
        compute::BufferId weights, std::size_t tokenId, std::size_t vocabSize, std::size_t cols) noexcept override;

    /// @copydoc compute::Backend::embeddingLookupQ4K
    [[nodiscard]] std::expected<void, compute::ErrorCode> embeddingLookupQ4K(compute::BufferId dst,
        compute::BufferId q4kWeights, std::size_t tokenId, std::size_t vocabSize, std::size_t cols) noexcept override;

    /// @copydoc compute::Backend::embeddingLookupQ5K
    [[nodiscard]] std::expected<void, compute::ErrorCode> embeddingLookupQ5K(compute::BufferId dst,
        compute::BufferId q5kWeights, std::size_t tokenId, std::size_t vocabSize, std::size_t cols) noexcept override;

    /// @copydoc compute::Backend::embeddingLookupQ6K
    [[nodiscard]] std::expected<void, compute::ErrorCode> embeddingLookupQ6K(compute::BufferId dst,
        compute::BufferId q6kWeights, std::size_t tokenId, std::size_t vocabSize, std::size_t cols) noexcept override;

    /// @copydoc compute::Backend::argmax
    [[nodiscard]] std::expected<void, compute::ErrorCode> argmax(
        compute::BufferId outVal, compute::BufferId outIdx, compute::BufferId x, std::size_t count) noexcept override;

    /// @copydoc compute::Backend::filterLogitsAbove
    [[nodiscard]] std::expected<void, compute::ErrorCode> filterLogitsAbove(
        const compute::FilterLogitsAboveParams& params) noexcept override;

    /// @copydoc compute::Backend::applyTokenPenalties
    [[nodiscard]] std::expected<void, compute::ErrorCode> applyTokenPenalties(
        const compute::ApplyTokenPenaltiesParams& params) noexcept override;

    /// @copydoc compute::Backend::topKSelect
    [[nodiscard]] std::expected<void, compute::ErrorCode> topKSelect(compute::BufferId outVals,
        compute::BufferId outIds, compute::BufferId x, std::size_t count, std::size_t k) noexcept override;

    /// @copydoc compute::Backend::argmaxBatch
    [[nodiscard]] std::expected<void, compute::ErrorCode> argmaxBatch(
        const compute::ArgmaxBatchParams& params) noexcept override;

    /// @copydoc compute::Backend::topKSelectBatch
    [[nodiscard]] std::expected<void, compute::ErrorCode> topKSelectBatch(
        const compute::TopKSelectBatchParams& params) noexcept override;

    /// @copydoc compute::Backend::copyFloatSlice
    [[nodiscard]] std::expected<void, compute::ErrorCode> copyFloatSlice(
        compute::BufferId dst, compute::BufferId src, std::size_t srcOffsetElems, std::size_t count) noexcept override;

    /// @copydoc compute::Backend::matMatF32
    [[nodiscard]] std::expected<void, compute::ErrorCode> matMatF32(
        const compute::MatMatParams& params) noexcept override;

    /// @copydoc compute::Backend::matMatQ4K
    [[nodiscard]] std::expected<void, compute::ErrorCode> matMatQ4K(
        const compute::MatMatParams& params) noexcept override;

    /// @copydoc compute::Backend::matMatQ5K
    [[nodiscard]] std::expected<void, compute::ErrorCode> matMatQ5K(
        const compute::MatMatParams& params) noexcept override;

    /// @copydoc compute::Backend::matMatQ6K
    [[nodiscard]] std::expected<void, compute::ErrorCode> matMatQ6K(
        const compute::MatMatParams& params) noexcept override;

    /// @copydoc compute::Backend::matMatIQ4XS
    [[nodiscard]] std::expected<void, compute::ErrorCode> matMatIQ4XS(
        const compute::MatMatParams& params) noexcept override;

    /// @copydoc compute::Backend::embeddingLookupBatchF32
    [[nodiscard]] std::expected<void, compute::ErrorCode> embeddingLookupBatchF32(
        const compute::EmbeddingBatchParams& params) noexcept override;

    /// @copydoc compute::Backend::embeddingLookupBatchQ4K
    [[nodiscard]] std::expected<void, compute::ErrorCode> embeddingLookupBatchQ4K(
        const compute::EmbeddingBatchParams& params) noexcept override;

    /// @copydoc compute::Backend::embeddingLookupBatchQ5K
    [[nodiscard]] std::expected<void, compute::ErrorCode> embeddingLookupBatchQ5K(
        const compute::EmbeddingBatchParams& params) noexcept override;

    /// @copydoc compute::Backend::embeddingLookupBatchQ6K
    [[nodiscard]] std::expected<void, compute::ErrorCode> embeddingLookupBatchQ6K(
        const compute::EmbeddingBatchParams& params) noexcept override;

    /// @copydoc compute::Backend::rmsNormBatch
    [[nodiscard]] std::expected<void, compute::ErrorCode> rmsNormBatch(
        const compute::RmsNormBatchParams& params) noexcept override;

    /// @copydoc compute::Backend::addRmsNormBatch
    [[nodiscard]] std::expected<void, compute::ErrorCode> addRmsNormBatch(
        const compute::AddRmsNormBatchParams& params) noexcept override;

    /// @copydoc compute::Backend::ropeBatch
    [[nodiscard]] std::expected<void, compute::ErrorCode> ropeBatch(
        const compute::RopeBatchParams& params) noexcept override;

    /// @copydoc compute::Backend::kvCacheAppendBatch
    [[nodiscard]] std::expected<void, compute::ErrorCode> kvCacheAppendBatch(
        const compute::KvCacheAppendBatchParams& params) noexcept override;

    /// @copydoc compute::Backend::causalConv1dSiluBatch
    [[nodiscard]] std::expected<void, compute::ErrorCode> causalConv1dSiluBatch(
        const compute::CausalConv1dSiluBatchParams& params) noexcept override;

    /// @copydoc compute::Backend::deltaNetPrepareBatch
    [[nodiscard]] std::expected<void, compute::ErrorCode> deltaNetPrepareBatch(
        const compute::DeltaNetPrepareBatchParams& params) noexcept override;

    /// @copydoc compute::Backend::gatedDeltaNetBatch
    [[nodiscard]] std::expected<void, compute::ErrorCode> gatedDeltaNetBatch(
        const compute::GatedDeltaNetBatchParams& params) noexcept override;

    /// @copydoc compute::Backend::copyBuffer
    [[nodiscard]] std::expected<void, compute::ErrorCode> copyBuffer(compute::BufferId dst, compute::BufferId src,
        std::size_t byteSize, std::size_t dstOffset = 0, std::size_t srcOffset = 0) noexcept override;

    /// @copydoc compute::Backend::matVecQ80
    [[nodiscard]] std::expected<void, compute::ErrorCode> matVecQ80(compute::BufferId dst, compute::BufferId q80Weights,
        compute::BufferId vec, std::size_t rows, std::size_t cols) noexcept override;

    /// @copydoc compute::Backend::matMatQ80
    [[nodiscard]] std::expected<void, compute::ErrorCode> matMatQ80(
        const compute::MatMatParams& params) noexcept override;

    /// @copydoc compute::Backend::causalConv1dSiluBatchSnap
    [[nodiscard]] std::expected<void, compute::ErrorCode> causalConv1dSiluBatchSnap(
        const compute::CausalConv1dSiluBatchSnapParams& params) noexcept override;

    /// @copydoc compute::Backend::gatedDeltaNetBatchSnap
    [[nodiscard]] std::expected<void, compute::ErrorCode> gatedDeltaNetBatchSnap(
        const compute::GatedDeltaNetBatchSnapParams& params) noexcept override;

    /// @copydoc compute::Backend::gqaAttentionBatch
    [[nodiscard]] std::expected<void, compute::ErrorCode> gqaAttentionBatch(
        const compute::GqaAttentionBatchParams& params) override;

    /// @copydoc compute::Backend::copyFloatSliceBatch
    [[nodiscard]] std::expected<void, compute::ErrorCode> copyFloatSliceBatch(
        const compute::CopyFloatSliceBatchParams& params) noexcept override;

    /// @copydoc compute::Backend::groupedRmsNorm
    [[nodiscard]] std::expected<void, compute::ErrorCode> groupedRmsNorm(
        const compute::GroupedRmsNormParams& params) noexcept override;

    /// @copydoc compute::Backend::hcActivateLo
    [[nodiscard]] std::expected<void, compute::ErrorCode> hcActivateLo(compute::BufferId loInject, std::size_t loDim,
        std::size_t hcCount, std::size_t batch = 1,
        compute::BufferId loOnlyDst = compute::invalidBufferId) noexcept override;

    /// @copydoc compute::Backend::hcCombineStreams
    [[nodiscard]] std::expected<void, compute::ErrorCode> hcCombineStreams(
        const compute::HcCombineStreamsParams& params) noexcept override;

    /// @copydoc compute::Backend::hcResidualInject
    [[nodiscard]] std::expected<void, compute::ErrorCode> hcResidualInject(
        const compute::HcResidualInjectParams& params) noexcept override;

    /// @copydoc compute::Backend::hcResidualInjectAndNorm
    [[nodiscard]] std::expected<void, compute::ErrorCode> hcResidualInjectAndNorm(
        const compute::HcResidualInjectAndNormParams& params) noexcept override;

    /// @copydoc compute::Backend::moeTopKRouter
    [[nodiscard]] std::expected<void, compute::ErrorCode> moeTopKRouter(
        const compute::MoeTopKRouterParams& params) noexcept override;

    /// @copydoc compute::Backend::moeMatVec
    [[nodiscard]] std::expected<void, compute::ErrorCode> moeMatVec(
        const compute::MoeMatVecParams& params) noexcept override;

    /// @copydoc compute::Backend::moeWeightedCombine
    [[nodiscard]] std::expected<void, compute::ErrorCode> moeWeightedCombine(
        const compute::MoeWeightedCombineParams& params) noexcept override;

    /// @copydoc compute::Backend::moeFusedSwiGlu
    [[nodiscard]] std::expected<void, compute::ErrorCode> moeFusedSwiGlu(
        const compute::MoeFusedSwiGluParams& params) noexcept override;

    /// @copydoc compute::Backend::moeMatVecTiered
    [[nodiscard]] std::expected<void, compute::ErrorCode> moeMatVecTiered(
        const compute::MoeMatVecTieredParams& params) noexcept override;

    /// @copydoc compute::Backend::moeFusedSwiGluTiered
    [[nodiscard]] std::expected<void, compute::ErrorCode> moeFusedSwiGluTiered(
        const compute::MoeFusedSwiGluTieredParams& params) noexcept override;

    /// @copydoc compute::Backend::moeBuildExpertSchedule
    [[nodiscard]] std::expected<void, compute::ErrorCode> moeBuildExpertSchedule(compute::BufferId expertOffsets,
        compute::BufferId sortedSlots, compute::BufferId expertIds, std::size_t activeCount,
        std::size_t numExperts) noexcept override;

    /// @copydoc compute::Backend::moeGroupedFusedSwiGlu
    [[nodiscard]] std::expected<void, compute::ErrorCode> moeGroupedFusedSwiGlu(
        const compute::MoeGroupedFusedSwiGluParams& params) noexcept override;

    /// @copydoc compute::Backend::moeGroupedMatMul
    [[nodiscard]] std::expected<void, compute::ErrorCode> moeGroupedMatMul(
        const compute::MoeGroupedMatMulParams& params) noexcept override;

    /// @copydoc compute::Backend::flush
    [[nodiscard]] std::expected<void, compute::ErrorCode> flush() noexcept override;

    /// @copydoc compute::Backend::f32ToF16
    [[nodiscard]] std::expected<void, compute::ErrorCode> f32ToF16(
        compute::BufferId dstF16, compute::BufferId srcF32, std::size_t count) noexcept override;

    /// @copydoc compute::Backend::f16ToF32
    [[nodiscard]] std::expected<void, compute::ErrorCode> f16ToF32(
        compute::BufferId dstF32, compute::BufferId srcF16, std::size_t count) noexcept override;

    /// @copydoc compute::Backend::headRmsNormRope
    [[nodiscard]] std::expected<void, compute::ErrorCode> headRmsNormRope(
        const compute::HeadRmsNormRopeParams& params) noexcept override;

    /// @copydoc compute::Backend::qSplitNormRope
    [[nodiscard]] std::expected<void, compute::ErrorCode> qSplitNormRope(
        const compute::QSplitNormRopeParams& params) noexcept override;

    /// @copydoc compute::Backend::kNormRopeKvStore
    [[nodiscard]] std::expected<void, compute::ErrorCode> kNormRopeKvStore(
        const compute::KNormRopeKvStoreParams& params) noexcept override;

    /// @copydoc compute::Backend::mtpConcatHc
    [[nodiscard]] std::expected<void, compute::ErrorCode> mtpConcatHc(
        const compute::MtpConcatHcParams& params) noexcept override;

    /// @copydoc compute::Backend::qsaAppendAndPoolKeys
    [[nodiscard]] std::expected<void, compute::ErrorCode> qsaAppendAndPoolKeys(
        const compute::QsaAppendAndPoolKeysParams& params) noexcept override;

    /// @copydoc compute::Backend::qsaScoreAndSelectTopK
    [[nodiscard]] std::expected<void, compute::ErrorCode> qsaScoreAndSelectTopK(
        const compute::QsaScoreAndSelectTopKParams& params) noexcept override;

    /// @copydoc compute::Backend::gqaAttentionSparse
    [[nodiscard]] std::expected<void, compute::ErrorCode> gqaAttentionSparse(
        const compute::GqaAttentionSparseParams& params) override;

    /// @copydoc compute::Backend::gqaAttentionBatchSparse
    [[nodiscard]] std::expected<void, compute::ErrorCode> gqaAttentionBatchSparse(
        const compute::GqaAttentionBatchSparseParams& params) override;

private:
    friend struct detail::KernelRegistry;

    /// @brief Private constructor used exclusively by `OpenCLBackend::create`.
    /// @param[in] lib Loaded OpenCL dynamic library handle.
    /// @throws None (noexcept).
    explicit OpenCLBackend(Library lib) noexcept
        : m_lib(std::move(lib))
    {
    }

    /// @brief Looks up a live buffer handle and verifies it holds at least `requiredBytes`.
    /// @param[in] id Buffer handle.
    /// @param[in] requiredBytes Minimum byte length required.
    /// @return `ClMem` handle on success, or `compute::ErrorCode`.
    /// @throws None (noexcept).
    [[nodiscard]] std::expected<ClMem, compute::ErrorCode> requireBuffer(
        compute::BufferId id, std::size_t requiredBytes) const noexcept;

    /// @brief Validates a list of buffer requirements and writes resolved `ClMem` handles.
    /// @param[in] specs Buffer validation specifications.
    /// @return Empty expected on success, or the first failing `compute::ErrorCode`.
    /// @throws None (noexcept).
    [[nodiscard]] std::expected<void, compute::ErrorCode> requireBuffers(
        std::initializer_list<detail::BufferSpec> specs) const noexcept;

    /// @brief Enqueues a 1D kernel asynchronously on the in-order command queue.
    /// @param[in] kernel Compiled `cl_kernel` handle.
    /// @param[in] globalWorkSize Global 1D work-item count (`>= 1`).
    /// @return Empty expected on success, or `compute::ErrorCode::BackendFailure`.
    /// @throws None (noexcept).
    [[nodiscard]] std::expected<void, compute::ErrorCode> launch1D(
        ClKernel kernel, std::size_t globalWorkSize) const noexcept;

    /// @brief Enqueues a 1D kernel with explicit local workgroup size asynchronously on the in-order command queue.
    /// @param[in] kernel Compiled `cl_kernel` handle.
    /// @param[in] globalWorkSize Global 1D work-item count (must be multiple of `localWorkSize`).
    /// @param[in] localWorkSize Local 1D workgroup size (`>= 1`).
    /// @return Empty expected on success, or `compute::ErrorCode::BackendFailure`.
    /// @throws None (noexcept).
    [[nodiscard]] std::expected<void, compute::ErrorCode> launch1DWithLocal(
        ClKernel kernel, std::size_t globalWorkSize, std::size_t localWorkSize) const noexcept;

    /// @brief Enqueues a 2D kernel with explicit local workgroup dimensions asynchronously.
    /// @param[in] kernel Compiled `cl_kernel` handle.
    /// @param[in] global0 Global size along dimension 0.
    /// @param[in] global1 Global size along dimension 1.
    /// @param[in] local0 Local workgroup size along dimension 0.
    /// @param[in] local1 Local workgroup size along dimension 1.
    /// @return Empty expected on success, or `compute::ErrorCode::BackendFailure`.
    /// @throws None (noexcept).
    [[nodiscard]] std::expected<void, compute::ErrorCode> launch2DWithLocal(ClKernel kernel, std::size_t global0,
        std::size_t global1, std::size_t local0, std::size_t local1) const noexcept;

    /// @brief Stores a `ClEvent` in `m_fences` and returns its `compute::FenceId`.
    /// @param[in] event Live OpenCL event handle (ownership transferred).
    /// @return Packed `compute::FenceId`.
    /// @throws None (noexcept).
    [[nodiscard]] compute::FenceId storeFence(ClEvent event) noexcept;

    /// @brief Builds the embedded OpenCL program for `activeProfile` and records any build log.
    /// @param[in] activeProfile Kernel profile identifier (`"generic"` or `"amd/gfx1200"`).
    /// @return Empty expected on success, or `compute::ErrorCode::BackendFailure`.
    /// @throws std::bad_alloc when source vectors or build log fail to allocate.
    [[nodiscard]] std::expected<void, compute::ErrorCode> buildProgram(std::string_view activeProfile);

    /// @brief Resolves all required generic and profile-specific OpenCL kernels from `m_program`.
    /// @param[in] activeProfile Kernel profile identifier (`"generic"` or `"amd/gfx1200"`).
    /// @return Empty expected on success, or `compute::ErrorCode::BackendFailure`.
    /// @throws None (noexcept).
    [[nodiscard]] std::expected<void, compute::ErrorCode> initKernels(std::string_view activeProfile) noexcept;

    /// @brief Releases every live OpenCL kernel handle owned by this backend.
    /// @throws None (noexcept).
    void releaseKernels() noexcept;

    /// @brief Allocates internal scratch buffers for argmax, top-K, and Split-K GQA reductions.
    /// @return Empty expected on success, or `compute::ErrorCode::BackendFailure`.
    /// @throws None (noexcept).
    [[nodiscard]] std::expected<void, compute::ErrorCode> initScratchBuffers() noexcept;

    /// @brief Allocates and maps the optional pinned PCIe staging buffer.
    /// @throws None (noexcept).
    void initPinnedStaging() noexcept;

    /// @brief Releases all internal scratch and pinned staging buffers.
    /// @throws None (noexcept).
    void releaseScratchBuffers() noexcept;

    /// @brief Drains queues and releases all user buffers and event fences.
    /// @throws None (noexcept).
    void releaseBuffersAndFences() noexcept;

    Library m_lib; ///< Owned `dlopen` handle (`OCL-001`).
};

} // namespace opencl
