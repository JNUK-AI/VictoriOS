#pragma once

#include "compute/Backend.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace compute {

/// @brief Runtime options controlling `CpuBackend` kernel selection and threading (`REQ-008`, `COMP-005`).
/// @satisfies COMP-001-05
struct CpuOptions {
    /// @brief `Auto` selects best host tier (`amd/zen3` or `x86_64/generic`); `Generic` forces scalar oracle.
    KernelProfile profile { KernelProfile::Auto };
    /// @brief Worker thread count (`0` uses `std::thread::hardware_concurrency()`, clamped to `>= 1`).
    std::size_t numThreads { 0 };
    std::string profileOverride {}; ///< Optional explicit profile (`"generic"`, `"x86_64/generic"`, `"amd/zen3"`).
};

/// @brief Active CPU kernel dispatch tier selected at construction (`COMP-005`).
/// @satisfies COMP-001-05
enum class CpuKernelTier : std::uint8_t {
    Generic, ///< Portable scalar ISO C++23 oracle (`kernels/generic/`).
    X8664Generic, ///< Baseline x86-64 fused SSE2 + `std::thread` (`kernels/x86_64/generic/`).
    AmdZen3 ///< CPUID/XGETBV-gated AMD Zen 3 AVX2+FMA3+F16C (`kernels/amd/zen3/`).
};

/// @brief Portable C++23 CPU reference implementation of `compute::Backend` (`REQ-007`, `REQ-008`, `REQ-009`,
/// `COMP-005`).
/// @details Works on any `POSIX.1-2024` host with zero external dependencies. Supports both the
///          portable scalar `generic/` oracle and the multi-threaded SSE2 `x86_64/generic/` baseline.
/// @satisfies COMP-001-05
class CpuBackend final : public Backend {
public:
    /// @brief Constructs a `CpuBackend` instance with the requested kernel profile and thread count.
    /// @param[in] options Optional kernel profile and worker thread count configuration.
    /// @throws std::bad_alloc when initialising `BackendInfo` strings or the worker pool fails.
    explicit CpuBackend(CpuOptions options = {})
    {
        init(std::move(options));
    }

    /// @brief Shuts down any worker thread pool and releases host buffers.
    /// @throws None (noexcept).
    ~CpuBackend() noexcept override
    {
        shutdown();
    }

    /// @brief Deleted copy constructor (backend owns unique host buffers and pool).
    CpuBackend(const CpuBackend&) = delete;
    /// @brief Deleted copy assignment operator (backend owns unique host buffers and pool).
    CpuBackend& operator=(const CpuBackend&) = delete;
    /// @brief Deleted move constructor (backend manages live worker threads).
    CpuBackend(CpuBackend&&) = delete;
    /// @brief Deleted move assignment operator (backend manages live worker threads).
    CpuBackend& operator=(CpuBackend&&) = delete;

    /// @brief Returns metadata describing the CPU reference backend.
    /// @return Const reference to `BackendInfo`.
    /// @throws None (noexcept).
    [[nodiscard]] const BackendInfo& info() const noexcept override
    {
        return m_info;
    }

    /// @brief Returns the count of currently live allocated buffers (leak check helper).
    /// @return Number of live buffers.
    /// @throws None (noexcept).
    [[nodiscard]] std::size_t liveBufferCount() const noexcept
    {
        return m_buffers.size();
    }

    /// @copydoc Backend::allocate
    [[nodiscard]] std::expected<BufferId, ErrorCode> allocate(std::size_t byteSize) override;

    /// @copydoc Backend::free
    // misra-cpp23-exempt: MISRA-M23-004 (std-expected) - virtual buffer free method returns std::expected
    [[nodiscard]] std::expected<void, ErrorCode> free(BufferId id) noexcept override;

    /// @copydoc Backend::bufferSize
    [[nodiscard]] std::expected<std::size_t, ErrorCode> bufferSize(BufferId id) const noexcept override;

    /// @copydoc Backend::upload
    [[nodiscard]] std::expected<void, ErrorCode> upload(
        BufferId dst, std::span<const std::byte> src, std::size_t dstOffset = 0) noexcept override;

    /// @copydoc Backend::download
    [[nodiscard]] std::expected<void, ErrorCode> download(
        BufferId src, std::span<std::byte> dst, std::size_t srcOffset = 0) const noexcept override;

    /// @copydoc Backend::add
    [[nodiscard]] std::expected<void, ErrorCode> add(
        BufferId dst, BufferId a, BufferId b, std::size_t count) noexcept override;

    /// @copydoc Backend::rmsNorm
    [[nodiscard]] std::expected<void, ErrorCode> rmsNorm(
        BufferId dst, BufferId x, BufferId weight, std::size_t count, float eps) noexcept override;

    /// @copydoc Backend::siluMul
    [[nodiscard]] std::expected<void, ErrorCode> siluMul(
        BufferId dst, BufferId gate, BufferId up, std::size_t count) noexcept override;

    /// @copydoc Backend::softmax
    [[nodiscard]] std::expected<void, ErrorCode> softmax(BufferId dst, BufferId x, std::size_t count) noexcept override;

    /// @copydoc Backend::rope
    [[nodiscard]] std::expected<void, ErrorCode> rope(const RopeParams& params) noexcept override;

    /// @copydoc Backend::matVecF32
    [[nodiscard]] std::expected<void, ErrorCode> matVecF32(
        BufferId dst, BufferId weights, BufferId vec, std::size_t rows, std::size_t cols) noexcept override;

    /// @copydoc Backend::matVecQ4K
    [[nodiscard]] std::expected<void, ErrorCode> matVecQ4K(
        BufferId dst, BufferId q4kWeights, BufferId vec, std::size_t rows, std::size_t cols) noexcept override;

    /// @copydoc Backend::matVecQ5K
    [[nodiscard]] std::expected<void, ErrorCode> matVecQ5K(
        BufferId dst, BufferId q5kWeights, BufferId vec, std::size_t rows, std::size_t cols) noexcept override;

    /// @copydoc Backend::matVecQ6K
    [[nodiscard]] std::expected<void, ErrorCode> matVecQ6K(
        BufferId dst, BufferId q6kWeights, BufferId vec, std::size_t rows, std::size_t cols) noexcept override;

    /// @copydoc Backend::matVecIQ4XS
    [[nodiscard]] std::expected<void, ErrorCode> matVecIQ4XS(
        BufferId dst, BufferId iq4xsWeights, BufferId vec, std::size_t rows, std::size_t cols) noexcept override;

    /// @copydoc Backend::matMatIQ4XS
    [[nodiscard]] std::expected<void, ErrorCode> matMatIQ4XS(const MatMatParams& params) noexcept override;

    /// @copydoc Backend::gatedDeltaNetStep
    [[nodiscard]] std::expected<void, ErrorCode> gatedDeltaNetStep(
        const GatedDeltaNetStepParams& params) noexcept override;

    /// @copydoc Backend::gqaAttention
    [[nodiscard]] std::expected<void, ErrorCode> gqaAttention(const GqaAttentionParams& params) override;

    /// @copydoc Backend::splitInterleaved
    [[nodiscard]] std::expected<void, ErrorCode> splitInterleaved(BufferId firstOut, BufferId secondOut, BufferId src,
        std::size_t numGroups, std::size_t halfWidth) noexcept override;

    /// @copydoc Backend::headRmsNorm
    [[nodiscard]] std::expected<void, ErrorCode> headRmsNorm(const HeadRmsNormParams& params) noexcept override;

    /// @copydoc Backend::headRmsNormSigmoidMul
    [[nodiscard]] std::expected<void, ErrorCode> headRmsNormSigmoidMul(
        const HeadRmsNormSigmoidMulParams& params) noexcept override;

    /// @copydoc Backend::sigmoidMul
    [[nodiscard]] std::expected<void, ErrorCode> sigmoidMul(
        BufferId dst, BufferId a, BufferId gate, std::size_t count) noexcept override;

    /// @copydoc Backend::kvCacheAppend
    [[nodiscard]] std::expected<void, ErrorCode> kvCacheAppend(const KvCacheAppendParams& params) noexcept override;

    /// @copydoc Backend::causalConv1dSilu
    [[nodiscard]] std::expected<void, ErrorCode> causalConv1dSilu(
        const CausalConv1dSiluParams& params) noexcept override;

    /// @copydoc Backend::deltaNetPrepare
    [[nodiscard]] std::expected<void, ErrorCode> deltaNetPrepare(const DeltaNetPrepareParams& params) noexcept override;

    /// @copydoc Backend::gatedRmsNormSilu
    [[nodiscard]] std::expected<void, ErrorCode> gatedRmsNormSilu(
        const GatedRmsNormSiluParams& params) noexcept override;

    /// @copydoc Backend::addRmsNorm
    [[nodiscard]] std::expected<void, ErrorCode> addRmsNorm(const AddRmsNormParams& params) noexcept override;

    /// @copydoc Backend::fusedSwiGluQ4K
    [[nodiscard]] std::expected<void, ErrorCode> fusedSwiGluQ4K(const FusedSwiGluParams& params) noexcept override;

    /// @copydoc Backend::fusedSwiGluQ5K
    [[nodiscard]] std::expected<void, ErrorCode> fusedSwiGluQ5K(const FusedSwiGluParams& params) noexcept override;

    /// @copydoc Backend::fusedSwiGluQ6K
    [[nodiscard]] std::expected<void, ErrorCode> fusedSwiGluQ6K(const FusedSwiGluParams& params) noexcept override;

    /// @copydoc Backend::fusedSwiGluQ80
    [[nodiscard]] std::expected<void, ErrorCode> fusedSwiGluQ80(const FusedSwiGluParams& params) noexcept override;

    /// @copydoc Backend::embeddingLookupF32
    [[nodiscard]] std::expected<void, ErrorCode> embeddingLookupF32(
        BufferId dst, BufferId weights, std::size_t tokenId, std::size_t vocabSize, std::size_t cols) noexcept override;

    /// @copydoc Backend::embeddingLookupQ4K
    [[nodiscard]] std::expected<void, ErrorCode> embeddingLookupQ4K(BufferId dst, BufferId q4kWeights,
        std::size_t tokenId, std::size_t vocabSize, std::size_t cols) noexcept override;

    /// @copydoc Backend::embeddingLookupQ5K
    [[nodiscard]] std::expected<void, ErrorCode> embeddingLookupQ5K(BufferId dst, BufferId q5kWeights,
        std::size_t tokenId, std::size_t vocabSize, std::size_t cols) noexcept override;

    /// @copydoc Backend::embeddingLookupQ6K
    [[nodiscard]] std::expected<void, ErrorCode> embeddingLookupQ6K(BufferId dst, BufferId q6kWeights,
        std::size_t tokenId, std::size_t vocabSize, std::size_t cols) noexcept override;

    /// @copydoc Backend::argmax
    [[nodiscard]] std::expected<void, ErrorCode> argmax(
        BufferId outVal, BufferId outIdx, BufferId x, std::size_t count) noexcept override;

    /// @copydoc Backend::filterLogitsAbove
    [[nodiscard]] std::expected<void, ErrorCode> filterLogitsAbove(
        const FilterLogitsAboveParams& params) noexcept override;

    /// @copydoc Backend::applyTokenPenalties
    [[nodiscard]] std::expected<void, ErrorCode> applyTokenPenalties(
        const ApplyTokenPenaltiesParams& params) noexcept override;

    /// @copydoc Backend::topKSelect
    [[nodiscard]] std::expected<void, ErrorCode> topKSelect(
        BufferId outVals, BufferId outIds, BufferId x, std::size_t count, std::size_t k) noexcept override;

    /// @copydoc Backend::copyFloatSlice
    [[nodiscard]] std::expected<void, ErrorCode> copyFloatSlice(
        BufferId dst, BufferId src, std::size_t srcOffsetElems, std::size_t count) noexcept override;

    /// @copydoc Backend::matMatF32
    [[nodiscard]] std::expected<void, ErrorCode> matMatF32(const MatMatParams& params) noexcept override;

    /// @copydoc Backend::matMatQ4K
    [[nodiscard]] std::expected<void, ErrorCode> matMatQ4K(const MatMatParams& params) noexcept override;

    /// @copydoc Backend::matMatQ5K
    [[nodiscard]] std::expected<void, ErrorCode> matMatQ5K(const MatMatParams& params) noexcept override;

    /// @copydoc Backend::matMatQ6K
    [[nodiscard]] std::expected<void, ErrorCode> matMatQ6K(const MatMatParams& params) noexcept override;

    /// @copydoc Backend::embeddingLookupBatchF32
    [[nodiscard]] std::expected<void, ErrorCode> embeddingLookupBatchF32(
        const EmbeddingBatchParams& params) noexcept override;

    /// @copydoc Backend::embeddingLookupBatchQ4K
    [[nodiscard]] std::expected<void, ErrorCode> embeddingLookupBatchQ4K(
        const EmbeddingBatchParams& params) noexcept override;

    /// @copydoc Backend::embeddingLookupBatchQ5K
    [[nodiscard]] std::expected<void, ErrorCode> embeddingLookupBatchQ5K(
        const EmbeddingBatchParams& params) noexcept override;

    /// @copydoc Backend::embeddingLookupBatchQ6K
    [[nodiscard]] std::expected<void, ErrorCode> embeddingLookupBatchQ6K(
        const EmbeddingBatchParams& params) noexcept override;

    /// @copydoc Backend::copyBuffer
    [[nodiscard]] std::expected<void, ErrorCode> copyBuffer(BufferId dst, BufferId src, std::size_t byteSize,
        std::size_t dstOffset = 0, std::size_t srcOffset = 0) noexcept override;

    /// @copydoc Backend::matVecQ80
    [[nodiscard]] std::expected<void, ErrorCode> matVecQ80(
        BufferId dst, BufferId q80Weights, BufferId vec, std::size_t rows, std::size_t cols) noexcept override;

    /// @copydoc Backend::matMatQ80
    [[nodiscard]] std::expected<void, ErrorCode> matMatQ80(const MatMatParams& params) noexcept override;

    /// @copydoc Backend::causalConv1dSiluBatchSnap
    [[nodiscard]] std::expected<void, ErrorCode> causalConv1dSiluBatchSnap(
        const CausalConv1dSiluBatchSnapParams& params) noexcept override;

    /// @copydoc Backend::gatedDeltaNetBatchSnap
    [[nodiscard]] std::expected<void, ErrorCode> gatedDeltaNetBatchSnap(
        const GatedDeltaNetBatchSnapParams& params) noexcept override;

    /// @copydoc Backend::rmsNormBatch
    [[nodiscard]] std::expected<void, ErrorCode> rmsNormBatch(const RmsNormBatchParams& params) noexcept override;

    /// @copydoc Backend::addRmsNormBatch
    [[nodiscard]] std::expected<void, ErrorCode> addRmsNormBatch(const AddRmsNormBatchParams& params) noexcept override;

    /// @copydoc Backend::ropeBatch
    [[nodiscard]] std::expected<void, ErrorCode> ropeBatch(const RopeBatchParams& params) noexcept override;

    /// @copydoc Backend::kvCacheAppendBatch
    [[nodiscard]] std::expected<void, ErrorCode> kvCacheAppendBatch(
        const KvCacheAppendBatchParams& params) noexcept override;

    /// @copydoc Backend::causalConv1dSiluBatch
    [[nodiscard]] std::expected<void, ErrorCode> causalConv1dSiluBatch(
        const CausalConv1dSiluBatchParams& params) noexcept override;

    /// @copydoc Backend::deltaNetPrepareBatch
    [[nodiscard]] std::expected<void, ErrorCode> deltaNetPrepareBatch(
        const DeltaNetPrepareBatchParams& params) noexcept override;

    /// @copydoc Backend::gatedDeltaNetBatch
    [[nodiscard]] std::expected<void, ErrorCode> gatedDeltaNetBatch(
        const GatedDeltaNetBatchParams& params) noexcept override;

    /// @copydoc Backend::gqaAttentionBatch
    [[nodiscard]] std::expected<void, ErrorCode> gqaAttentionBatch(const GqaAttentionBatchParams& params) override;

    /// @copydoc Backend::packedCausalAttention
    [[nodiscard]] std::expected<void, ErrorCode> packedCausalAttention(
        const PackedCausalAttnParams& params) noexcept override;

    /// @copydoc Backend::copyFloatSliceBatch
    [[nodiscard]] std::expected<void, ErrorCode> copyFloatSliceBatch(
        const CopyFloatSliceBatchParams& params) noexcept override;

    /// @copydoc Backend::groupedRmsNorm
    [[nodiscard]] std::expected<void, ErrorCode> groupedRmsNorm(const GroupedRmsNormParams& params) noexcept override;

    /// @copydoc Backend::hcActivateLo
    [[nodiscard]] std::expected<void, ErrorCode> hcActivateLo(BufferId loInject, std::size_t loDim, std::size_t hcCount,
        std::size_t batch = 1, BufferId loOnlyDst = invalidBufferId) noexcept override;

    /// @copydoc Backend::hcCombineStreams
    [[nodiscard]] std::expected<void, ErrorCode> hcCombineStreams(
        const HcCombineStreamsParams& params) noexcept override;

    /// @copydoc Backend::hcUpCombine
    [[nodiscard]] std::expected<void, ErrorCode> hcUpCombine(const HcUpCombineParams& params) noexcept override;

    /// @copydoc Backend::hcUpCombineQ80
    [[nodiscard]] std::expected<void, ErrorCode> hcUpCombineQ80(const HcUpCombineQ80Params& params) noexcept override;

    /// @copydoc Backend::pleNormGate
    [[nodiscard]] std::expected<void, ErrorCode> pleNormGate(const PleNormGateParams& params) noexcept override;

    /// @copydoc Backend::pleCircularConv1dAdd
    [[nodiscard]] std::expected<void, ErrorCode> pleCircularConv1dAdd(
        const PleCircularConv1dAddParams& params) noexcept override;

    /// @copydoc Backend::hcStreamMean
    [[nodiscard]] std::expected<void, ErrorCode> hcStreamMean(
        BufferId dst, BufferId resHc, std::size_t hcCount, std::size_t hiddenDim, std::size_t batch) noexcept override;

    /// @copydoc Backend::hcStreamMeanStrided
    [[nodiscard]] std::expected<void, ErrorCode> hcStreamMeanStrided(
        const HcStreamMeanStridedParams& params) noexcept override;

    /// @copydoc Backend::dflash2DynamicConv
    [[nodiscard]] std::expected<void, ErrorCode> dflash2DynamicConv(
        const Dflash2DynamicConvParams& params) noexcept override;

    /// @copydoc Backend::hcResidualInject
    [[nodiscard]] std::expected<void, ErrorCode> hcResidualInject(
        const HcResidualInjectParams& params) noexcept override;

    /// @copydoc Backend::hcResidualInjectAndNorm
    [[nodiscard]] std::expected<void, ErrorCode> hcResidualInjectAndNorm(
        const HcResidualInjectAndNormParams& params) noexcept override;

    /// @copydoc Backend::moeTopKRouter
    [[nodiscard]] std::expected<void, ErrorCode> moeTopKRouter(const MoeTopKRouterParams& params) noexcept override;

    /// @copydoc Backend::moeMatVec
    [[nodiscard]] std::expected<void, ErrorCode> moeMatVec(const MoeMatVecParams& params) noexcept override;

    /// @copydoc Backend::moeMatVecTiered
    [[nodiscard]] std::expected<void, ErrorCode> moeMatVecTiered(const MoeMatVecTieredParams& params) noexcept override;

    /// @copydoc Backend::moeFusedSwiGluTiered
    [[nodiscard]] std::expected<void, ErrorCode> moeFusedSwiGluTiered(
        const MoeFusedSwiGluTieredParams& params) noexcept override;

    /// @copydoc Backend::moeWeightedCombine
    [[nodiscard]] std::expected<void, ErrorCode> moeWeightedCombine(
        const MoeWeightedCombineParams& params) noexcept override;

    /// @copydoc Backend::moeFusedSwiGlu
    [[nodiscard]] std::expected<void, ErrorCode> moeFusedSwiGlu(const MoeFusedSwiGluParams& params) noexcept override;

    /// @copydoc Backend::moeBuildExpertSchedule
    [[nodiscard]] std::expected<void, ErrorCode> moeBuildExpertSchedule(BufferId expertOffsets, BufferId sortedSlots,
        BufferId expertIds, std::size_t activeCount, std::size_t numExperts) noexcept override;

    /// @copydoc Backend::moeGroupedFusedSwiGlu
    [[nodiscard]] std::expected<void, ErrorCode> moeGroupedFusedSwiGlu(
        const MoeGroupedFusedSwiGluParams& params) noexcept override;

    /// @copydoc Backend::moeGroupedMatMul
    [[nodiscard]] std::expected<void, ErrorCode> moeGroupedMatMul(
        const MoeGroupedMatMulParams& params) noexcept override;

    /// @copydoc Backend::flush
    [[nodiscard]] std::expected<void, ErrorCode> flush() noexcept override;

    /// @copydoc Backend::f32ToF16
    [[nodiscard]] std::expected<void, ErrorCode> f32ToF16(
        BufferId dstF16, BufferId srcF32, std::size_t count) noexcept override;

    /// @copydoc Backend::f16ToF32
    [[nodiscard]] std::expected<void, ErrorCode> f16ToF32(
        BufferId dstF32, BufferId srcF16, std::size_t count) noexcept override;

    /// @copydoc Backend::headRmsNormRope
    [[nodiscard]] std::expected<void, ErrorCode> headRmsNormRope(const HeadRmsNormRopeParams& params) noexcept override;

    /// @copydoc Backend::kNormRopeKvStore
    [[nodiscard]] std::expected<void, ErrorCode> kNormRopeKvStore(
        const KNormRopeKvStoreParams& params) noexcept override;

    /// @copydoc Backend::mtpConcatHc
    [[nodiscard]] std::expected<void, ErrorCode> mtpConcatHc(const MtpConcatHcParams& params) noexcept override;

    /// @copydoc Backend::qsaAppendAndPoolKeys
    [[nodiscard]] std::expected<void, ErrorCode> qsaAppendAndPoolKeys(
        const QsaAppendAndPoolKeysParams& params) noexcept override;

    /// @copydoc Backend::qsaScoreAndSelectTopK
    [[nodiscard]] std::expected<void, ErrorCode> qsaScoreAndSelectTopK(
        const QsaScoreAndSelectTopKParams& params) noexcept override;

    /// @copydoc Backend::gqaAttentionSparse
    [[nodiscard]] std::expected<void, ErrorCode> gqaAttentionSparse(const GqaAttentionSparseParams& params) override;

    /// @copydoc Backend::gqaAttentionBatchSparse
    [[nodiscard]] std::expected<void, ErrorCode> gqaAttentionBatchSparse(
        const GqaAttentionBatchSparseParams& params) override;

private:
    /// @brief Looks up a mutable buffer and verifies it holds at least `requiredBytes`.
    /// @param[in] id Buffer handle.
    /// @param[in] requiredBytes Minimum required byte length.
    /// @return Pointer to backing vector, or `ErrorCode`.
    /// @throws None (noexcept).
    [[nodiscard]] std::expected<std::vector<std::byte>*, ErrorCode> requireMutable(
        BufferId id, std::size_t requiredBytes) noexcept;

    /// @brief Looks up a const buffer and verifies it holds at least `requiredBytes`.
    /// @param[in] id Buffer handle.
    /// @param[in] requiredBytes Minimum required byte length.
    /// @return Pointer to backing vector, or `ErrorCode`.
    /// @throws None (noexcept).
    [[nodiscard]] std::expected<const std::vector<std::byte>*, ErrorCode> requireConst(
        BufferId id, std::size_t requiredBytes) const noexcept;

    /// @brief Initialises backend metadata, kernel tier, and worker thread pool.
    /// @param[in] options Kernel profile and thread configuration.
    void init(CpuOptions options);

    /// @brief Releases the worker thread pool deterministically.
    /// @throws None (noexcept).
    void shutdown() noexcept;

    /// @brief Opaque holder wrapping the x86-64 worker thread pool.
    struct PoolHolder;

    /// @brief Custom deleter for `PoolHolder` supporting incomplete-type `std::unique_ptr`.
    /// @satisfies COMP-001-05
    struct PoolDeleter {
        /// @brief Destroys a `PoolHolder` instance.
        /// @param[in] ptr Holder pointer to release.
        /// @throws None (noexcept).
        void operator()(const PoolHolder* ptr) const noexcept;
    };

    BackendInfo m_info; ///< Backend metadata.
    CpuKernelTier m_tier { CpuKernelTier::Generic }; ///< Active CPU kernel dispatch tier (`COMP-005`).
    std::unique_ptr<PoolHolder, PoolDeleter> m_pool; ///< Optional worker pool for SIMD tiers.
    std::uint64_t m_nextId { 1 }; ///< Monotonic handle generator.
    std::unordered_map<std::uint64_t, std::vector<std::byte>> m_buffers; ///< Live host buffers.
};

} // namespace compute
