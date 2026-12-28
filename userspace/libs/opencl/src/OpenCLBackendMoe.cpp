// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / OCL-001, OCL-002, OCL-003.
#include "OpenCLBackendInternal.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace opencl {

using detail::checkedMul;

namespace {

/// @brief Returns `true` for sub-4-bit `IQ*` MoE quantisation formats (`GGUF v3`, `REQ-019`, `OCL-002`).
/// @param[in] weightType GGUF tensor quantisation type.
/// @return `true` for `IQ2_XXS`, `IQ2_XS`, `IQ3_XXS`, `IQ3_S`, `IQ2_S`, or `IQ1_M`.
/// @throws None (noexcept).
/// @satisfies OCL-003-07
[[nodiscard]] bool isSub4IqType(gguf::TensorType weightType) noexcept
{
    return (weightType == gguf::TensorType::IQ2_XXS) || (weightType == gguf::TensorType::IQ2_XS)
        || (weightType == gguf::TensorType::IQ3_XXS) || (weightType == gguf::TensorType::IQ3_S)
        || (weightType == gguf::TensorType::IQ2_S) || (weightType == gguf::TensorType::IQ1_M);
}

/// @brief Pairs an OpenCL MoE kernel handle with its quantisation block element count.
/// @satisfies OCL-003-07
struct MoeKernelSpec {
    ClKernel kernel { nullptr }; ///< Selected OpenCL kernel handle.
    std::size_t blockElems { 256 }; ///< Required column alignment in elements.
};

/// @brief Pairs grouped WMMA and CSR-deduplicated kernels for one quantisation type.
/// @satisfies OCL-003-07
struct MoeGroupedKernels {
    ClKernel wmma { nullptr }; ///< Expert-grouped WMMA prefill kernel.
    ClKernel dedup { nullptr }; ///< Small-batch CSR-deduplicated kernel.
};

/// @brief Computes workgroup row tiling for 4-wave CSR-deduplicated MoE launches.
/// @param[in] rows Output row count.
/// @param[in] numExperts Total expert count.
/// @param[in] activeCount Active token-expert slot count.
/// @return Number of row groups along dimension 0.
/// @throws None (noexcept).
/// @satisfies OCL-003-07
[[nodiscard]] std::size_t dedupRowGroups(std::size_t rows, std::size_t numExperts, std::size_t activeCount) noexcept
{
    std::size_t rowsPerWg = 4U;
    if (activeCount <= numExperts) {
        if (rows >= 256U)
            rowsPerWg = 16U;
    } else if ((rows >= 1024U) && (numExperts >= 64U)) {
        rowsPerWg = 64U;
    } else if ((rows >= 256U) && (numExperts >= 64U)) {
        rowsPerWg = 16U;
    } else {
        // Keep default rowsPerWg = 4 for small row counts or few experts.
    }
    return (rows + rowsPerWg - 1U) / rowsPerWg;
}

/// @brief Selects the dense or quantised MoE `MatVec` kernel for `weightType`.
/// @param[in] weightType GGUF tensor quantisation type.
/// @param[in] f32 F32 kernel handle.
/// @param[in] q4k Q4_K kernel handle.
/// @param[in] q5k Q5_K kernel handle.
/// @param[in] q6k Q6_K kernel handle.
/// @param[in] q80 Q8_0 kernel handle.
/// @param[in] iq4 IQ4_XS kernel handle.
/// @return Resolved `MoeKernelSpec` (`kernel == nullptr` when unsupported).
/// @throws None (noexcept).
/// @satisfies OCL-003-07
struct MoeMatVecTable {
    ClKernel f32 { nullptr }; ///< F32 MoE kernel.
    ClKernel q4k { nullptr }; ///< Q4_K MoE kernel.
    ClKernel q5k { nullptr }; ///< Q5_K MoE kernel.
    ClKernel q6k { nullptr }; ///< Q6_K MoE kernel.
    ClKernel q80 { nullptr }; ///< Q8_0 MoE kernel.
    ClKernel iq4 { nullptr }; ///< IQ4_XS MoE kernel.
    ClKernel iqSub4 { nullptr }; ///< Parametric sub-4-bit IQ* MoE kernel.
};

/// @brief Looks up a `MoeKernelSpec` from `table` by `weightType`.
/// @param[in] weightType GGUF tensor quantisation type.
/// @param[in] table Available MoE `MatVec` kernels.
/// @return Resolved `MoeKernelSpec` (`kernel == nullptr` when unsupported).
/// @throws None (noexcept).
/// @satisfies OCL-003-07
[[nodiscard]] MoeKernelSpec selectMoeMatVec(gguf::TensorType weightType, const MoeMatVecTable& table) noexcept
{
    if (weightType == gguf::TensorType::F32)
        return { table.f32, 1 };
    if (weightType == gguf::TensorType::Q4_K)
        return { table.q4k, 256 };
    if (weightType == gguf::TensorType::Q5_K)
        return { table.q5k, 256 };
    if (weightType == gguf::TensorType::Q6_K)
        return { table.q6k, 256 };
    if (weightType == gguf::TensorType::Q8_0)
        return { table.q80, 32 };
    if (weightType == gguf::TensorType::IQ4_XS)
        return { table.iq4, 256 };
    if (isSub4IqType(weightType))
        return { table.iqSub4, 256 };
    return {};
}

/// @brief Selects a Q4_K / Q5_K / IQ4_XS kernel handle by `weightType`.
/// @param[in] weightType GGUF tensor quantisation type.
/// @param[in] q4k Q4_K kernel handle.
/// @param[in] q5k Q5_K kernel handle.
/// @param[in] iq4 IQ4_XS kernel handle.
/// @return Matching kernel handle, or `nullptr` when unsupported.
/// @throws None (noexcept).
/// @satisfies OCL-003-07
[[nodiscard]] ClKernel selectTriQuantKernel(
    gguf::TensorType weightType, ClKernel q4k, ClKernel q5k, ClKernel iq4) noexcept
{
    if (weightType == gguf::TensorType::Q4_K)
        return q4k;
    if (weightType == gguf::TensorType::Q5_K)
        return q5k;
    if (weightType == gguf::TensorType::IQ4_XS)
        return iq4;
    return nullptr;
}

/// @brief Selects a Q4_K / Q5_K / Q6_K / IQ4_XS kernel handle by `weightType`.
/// @param[in] weightType GGUF tensor quantisation type.
/// @param[in] q4k Q4_K kernel handle.
/// @param[in] q5k Q5_K kernel handle.
/// @param[in] q6k Q6_K kernel handle.
/// @param[in] iq4 IQ4_XS kernel handle.
/// @return Matching kernel handle, or `nullptr` when unsupported.
/// @throws None (noexcept).
/// @satisfies OCL-003-07
[[nodiscard]] ClKernel selectQuadQuantKernel(
    gguf::TensorType weightType, ClKernel q4k, ClKernel q5k, ClKernel q6k, ClKernel iq4) noexcept
{
    if (weightType == gguf::TensorType::Q6_K)
        return q6k;
    return selectTriQuantKernel(weightType, q4k, q5k, iq4);
}

/// @brief Computes workgroup row count for MoE `MatVec` dispatch.
/// @param[in] rows Output row count.
/// @param[in] useSmallK Whether the 4-row small-K Q5_K kernel is active.
/// @param[in] useQ6KTwoRow Whether the 2-row Q6_K kernel is active.
/// @return Number of Wave32 row groups.
/// @throws None (noexcept).
/// @satisfies OCL-003-07
[[nodiscard]] std::size_t moeMatVecRowGroups(std::size_t rows, bool useSmallK, bool useQ6KTwoRow) noexcept
{
    if (useSmallK)
        return (rows + 3) / 4;
    if (useQ6KTwoRow)
        return (rows + 1) / 2;
    return rows;
}

/// @brief Validates non-zero grouped MoE dimensions.
/// @param[in] rows Output row count.
/// @param[in] cols Input column count.
/// @param[in] numExperts Total expert count.
/// @param[in] activeCount Active token-expert pair count.
/// @return `true` when all four dimensions are non-zero.
/// @throws None (noexcept).
/// @satisfies OCL-003-18
[[nodiscard]] bool validGroupedMoeDims(
    std::size_t rows, std::size_t cols, std::size_t numExperts, std::size_t activeCount) noexcept
{
    return (rows != 0) && (cols != 0) && (numExperts != 0) && (activeCount != 0);
}

/// @brief Computes effective input group size for MoE `MatVec` dispatch.
/// @param[in] xGroupSize Explicit group size (`0` uses `xStrided`).
/// @param[in] xStrided Whether each active slot reads a distinct input vector.
/// @param[in] activeCount Active token-expert pair count.
/// @return Effective group size (`>= 1`).
/// @throws None (noexcept).
/// @satisfies OCL-003-18
[[nodiscard]] std::size_t moeGroupSize(std::size_t xGroupSize, bool xStrided, std::size_t activeCount) noexcept
{
    if (xGroupSize > 0)
        return xGroupSize;
    return xStrided ? 1 : activeCount;
}

/// @brief Decides whether small-batch CSR-deduplicated MoE dispatch beats WMMA.
/// @param[in] dedupKernel Available deduplicated kernel handle.
/// @param[in] activeCount Active token-expert pair count.
/// @param[in] expertThreshold Active-count threshold relative to expert count.
/// @return `true` when deduplicated dispatch applies.
/// @throws None (noexcept).
/// @satisfies OCL-003-18
[[nodiscard]] bool shouldUseMoeDedup(
    ClKernel dedupKernel, std::size_t activeCount, std::size_t expertThreshold) noexcept
{
    return (dedupKernel != nullptr) && ((activeCount < 64) || (activeCount < expertThreshold));
}

/// @brief Returns `true` when `weightType` uses a valid `(rows, cols, activeCount)` MoE launch shape.
/// @param[in] rows Output row count.
/// @param[in] cols Input column count.
/// @param[in] activeCount Active expert count.
/// @return `true` when all three dimensions are non-zero.
/// @throws None (noexcept).
/// @satisfies OCL-003-18
[[nodiscard]] bool validMoeDims(std::size_t rows, std::size_t cols, std::size_t activeCount) noexcept
{
    return (rows != 0) && (cols != 0) && (activeCount != 0);
}

/// @brief Selects the effective grouped MoE kernel and dedup flag.
/// @param[in] kernels Candidate grouped MoE kernel handles.
/// @param[in] activeCount Active expert count.
/// @param[in] threshold Deduplication dispatch threshold.
/// @return Selected kernel handle paired with the dedup flag.
/// @throws None (noexcept).
/// @satisfies OCL-003-18
[[nodiscard]] std::pair<ClKernel, bool> pickGroupedKernel(
    const MoeGroupedKernels& kernels, std::size_t activeCount, std::size_t threshold) noexcept
{
    const bool useDedup = (kernels.wmma == nullptr) ? (kernels.dedup != nullptr)
                                                    : shouldUseMoeDedup(kernels.dedup, activeCount, threshold);
    return { useDedup ? kernels.dedup : kernels.wmma, useDedup };
}

/// @brief Computes CSR schedule buffer sizes `(offsetBytes, slotBytes)`.
/// @param[in] numExperts Total expert count.
/// @param[in] activeCount Active expert slot count.
/// @return Pair `{offsetBytes, slotBytes}` on success, or `std::nullopt` on overflow.
/// @throws None (noexcept).
/// @satisfies OCL-003-18
[[nodiscard]] std::optional<std::pair<std::size_t, std::size_t>> moeScheduleBytes(
    std::size_t numExperts, std::size_t activeCount) noexcept
{
    const std::optional<std::size_t> offBytes  = checkedMul(numExperts + 1, sizeof(std::uint32_t));
    const std::optional<std::size_t> slotBytes = checkedMul(activeCount, sizeof(std::uint32_t));
    if (!offBytes || !slotBytes) {
        return std::nullopt;
    }
    return std::pair<std::size_t, std::size_t> { *offBytes, *slotBytes };
}

/// @brief Sets optional sub-4-bit `qtype` argument when `isSub4` is `true`.
/// @param[in] api Resolved OpenCL API table.
/// @param[in] kernel Target OpenCL kernel handle.
/// @param[in] argIdx Kernel argument index for the quantisation type.
/// @param[in] isSub4 When `true`, binds `type` at `argIdx`.
/// @param[in] type Tensor quantisation type.
/// @return `true` when skipped or bound successfully.
/// @throws None (noexcept).
/// @satisfies OCL-003-18
[[nodiscard]] bool maybeSetSub4Qtype(
    const ApiTable& api, ClKernel kernel, unsigned int argIdx, bool isSub4, gguf::TensorType type) noexcept
{
    return !isSub4 || detail::setArgs(api, kernel, argIdx, static_cast<ClUInt>(type));
}

/// @brief Returns `true` when the specialised `Q5_K` `cols == 512` small-K kernel applies.
/// @param[in] kernel Specialised small-K kernel handle.
/// @param[in] type Tensor quantisation type.
/// @param[in] cols Inner dimension.
/// @return `true` when `kernel` is available for `Q5_K` with `cols == 512`.
/// @throws None (noexcept).
/// @satisfies OCL-003-18
[[nodiscard]] bool isQ5KSmallK(ClKernel kernel, gguf::TensorType type, std::size_t cols) noexcept
{
    return (kernel != nullptr) && (type == gguf::TensorType::Q5_K) && (cols == 512U);
}

/// @brief Computes `(global0, local0)` for row-parallel MoE dispatch.
/// @param[in] fourRow128 When `true`, launches 4 rows per 128-thread workgroup.
/// @param[in] rowGroups32 Workgroup count when launching 1 wave (`32` threads) per group.
/// @param[in] rows Output rows per expert.
/// @return Pair `{global0, local0}` for `launch2DWithLocal`.
/// @throws None (noexcept).
/// @satisfies OCL-003-18
[[nodiscard]] std::pair<std::size_t, std::size_t> moeRowLaunch1D(
    bool fourRow128, std::size_t rowGroups32, std::size_t rows) noexcept
{
    return fourRow128 ? std::pair<std::size_t, std::size_t> { ((rows + 3U) / 4U) * 128U, 128U }
                      : std::pair<std::size_t, std::size_t> { rowGroups32 * 32U, 32U };
}

} // namespace

std::expected<void, compute::ErrorCode> OpenCLBackend::moeTopKRouter(
    const compute::MoeTopKRouterParams& params) noexcept
{
    if ((params.numExperts == 0) || (params.topK == 0) || (params.topK > params.numExperts) || (params.topK > 16)
        || (params.batch == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    ClMem iB = nullptr;
    ClMem wB = nullptr;
    ClMem lB = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.expertIdsOut, params.batch * params.topK * sizeof(std::uint32_t), &iB },
            { params.expertWeightsOut, params.batch * params.topK * sizeof(float), &wB },
            { params.routerLogits, params.batch * params.numExperts * sizeof(float), &lB } });
        !ok)
        return ok;
    const bool useRdna4 = (m_kMoeTopKRouterRDNA4 != nullptr) && (params.numExperts <= 256);
    const ClKernel k    = useRdna4 ? m_kMoeTopKRouterRDNA4 : m_kMoeTopKRouter;
    if (!m_decodeBindings.router.bind(
            m_lib.api(), k, iB, wB, lB, static_cast<ClUInt>(params.numExperts), static_cast<ClUInt>(params.topK)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    const std::size_t local = static_cast<unsigned long>(useRdna4 ? 32 : 256);
    return launch2DWithLocal(k, local, params.batch, local, 1);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::moeMatVec(const compute::MoeMatVecParams& params) noexcept
{
    if (!validMoeDims(params.rows, params.cols, params.activeCount))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const MoeMatVecTable table { m_kMoeMatVecF32, m_kMoeMatVecQ4K, m_kMoeMatVecQ5K, m_kMoeMatVecQ6K, m_kMoeMatVecQ80,
        m_kMoeMatVecIQ4XS, m_kMoeMatVecIqSub4 };
    const MoeKernelSpec spec = selectMoeMatVec(params.weightType, table);
    if (!(spec.kernel != nullptr))
        return std::unexpected(compute::ErrorCode::NotSupported);
    if ((params.cols % spec.blockElems) != 0)
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::size_t groupSize = moeGroupSize(params.xGroupSize, params.xStrided, params.activeCount);
    const std::size_t xTokens   = (params.activeCount + groupSize - 1) / groupSize;
    ClMem dB                    = nullptr;
    ClMem wB                    = nullptr;
    ClMem xB                    = nullptr;
    ClMem iB                    = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.dst, params.activeCount * params.rows * sizeof(float), &dB },
            { params.weights, 1, &wB }, { params.x, xTokens * params.cols * sizeof(float), &xB },
            { params.expertIds, params.activeCount * sizeof(std::uint32_t), &iB } });
        !ok)
        return ok;
    const bool useSmallK        = isQ5KSmallK(m_kMoeMatVecQ5KSmallK, params.weightType, params.cols);
    const ClKernel launchKernel = useSmallK ? m_kMoeMatVecQ5KSmallK : spec.kernel;
    const bool isSub4           = isSub4IqType(params.weightType);

    const bool okArgs = detail::setArgs(m_lib.api(), launchKernel, 0, dB, wB, xB, iB, static_cast<ClUInt>(params.rows),
                            static_cast<ClUInt>(params.cols), static_cast<ClUInt>(groupSize))
        && maybeSetSub4Qtype(m_lib.api(), launchKernel, 7, isSub4, params.weightType);
    if (!okArgs)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    const std::size_t rowGroups = moeMatVecRowGroups(
        params.rows, useSmallK, m_moeMatVecQ6KTwoRow && (params.weightType == gguf::TensorType::Q6_K));
    const std::pair<std::size_t, std::size_t> grid
        = moeRowLaunch1D(m_moeIqSub4FourRow && isSub4, rowGroups, params.rows);
    return launch2DWithLocal(launchKernel, grid.first, params.activeCount, grid.second, 1U);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::moeWeightedCombine(
    const compute::MoeWeightedCombineParams& params) noexcept
{
    if ((params.hiddenDim == 0) || (params.topK == 0) || (params.batch == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    ClMem dB  = nullptr;
    ClMem eoB = nullptr;
    ClMem ewB = nullptr;
    ClMem sB  = nullptr;
    ClMem sgB = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.dst, params.batch * params.hiddenDim * sizeof(float), &dB },
            { params.expertOuts, params.batch * params.topK * params.hiddenDim * sizeof(float), &eoB },
            { params.expertWeights, params.batch * params.topK * sizeof(float), &ewB },
            { params.sharedOut, params.batch * params.hiddenDim * sizeof(float), &sB },
            { params.sharedGateLogit, params.batch * sizeof(float), &sgB } });
        !ok)
        return ok;
    if (!m_decodeBindings.combine.bind(m_lib.api(), m_kMoeWeightedCombine, dB, eoB, ewB, sB, sgB,
            static_cast<ClUInt>(params.hiddenDim), static_cast<ClUInt>(params.topK), static_cast<ClUInt>(params.batch)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1D(m_kMoeWeightedCombine, params.batch * params.hiddenDim);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::moeFusedSwiGlu(
    const compute::MoeFusedSwiGluParams& params) noexcept
{
    if (!validMoeDims(params.rows, params.cols, params.activeCount))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const bool isSub4     = isSub4IqType(params.weightType);
    const ClKernel kernel = isSub4
        ? m_kMoeFusedSwiGluIqSub4
        : selectTriQuantKernel(params.weightType, m_kMoeFusedSwiGluQ4K, m_kMoeFusedSwiGluQ5K, m_kMoeFusedSwiGluIQ4XS);
    if (!(kernel != nullptr))
        return std::unexpected(compute::ErrorCode::NotSupported);
    if ((params.cols % 256) != 0)
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::size_t effTopK = (params.topK > 0) ? params.topK : params.activeCount;
    const std::size_t xTokens = (params.activeCount + effTopK - 1) / effTopK;
    ClMem dB                  = nullptr;
    ClMem gB                  = nullptr;
    ClMem uB                  = nullptr;
    ClMem xB                  = nullptr;
    ClMem iB                  = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers(
            { { params.dst, params.activeCount * params.rows * sizeof(float), &dB }, { params.gateWeights, 1, &gB },
                { params.upWeights, 1, &uB }, { params.x, xTokens * params.cols * sizeof(float), &xB },
                { params.expertIds, params.activeCount * sizeof(std::uint32_t), &iB } });
        !ok)
        return ok;
    const bool okArgs = detail::setArgs(m_lib.api(), kernel, 0, dB, gB, uB, xB, iB, static_cast<ClUInt>(params.rows),
                            static_cast<ClUInt>(params.cols), static_cast<ClUInt>(effTopK))
        && maybeSetSub4Qtype(m_lib.api(), kernel, 8, isSub4, params.weightType);
    if (!okArgs)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    const std::pair<std::size_t, std::size_t> grid
        = moeRowLaunch1D(m_moeIqSub4FourRow && isSub4, params.rows, params.rows);
    return launch2DWithLocal(kernel, grid.first, params.activeCount, grid.second, 1U);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::moeMatVecTiered(
    const compute::MoeMatVecTieredParams& params) noexcept
{
    if (params.expertRemap == compute::invalidBufferId) {
        return moeMatVec({ params.dst, params.weightsVram, params.weightType, params.x, params.expertIds, params.rows,
            params.cols, params.activeCount, params.xStrided, params.xGroupSize });
    }
    if (!validMoeDims(params.rows, params.cols, params.activeCount))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const bool isSub4     = isSub4IqType(params.weightType);
    const ClKernel kernel = isSub4 ? m_kMoeMatVecTieredIqSub4
                                   : selectQuadQuantKernel(params.weightType, m_kMoeMatVecTieredQ4K,
                                         m_kMoeMatVecTieredQ5K, m_kMoeMatVecTieredQ6K, m_kMoeMatVecTieredIQ4XS);
    if (!(kernel != nullptr))
        return std::unexpected(compute::ErrorCode::NotSupported);
    if ((params.cols % 256) != 0)
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::size_t groupSize = moeGroupSize(params.xGroupSize, params.xStrided, params.activeCount);
    const std::size_t xTokens   = (params.activeCount + groupSize - 1) / groupSize;
    ClMem dB                    = nullptr;
    ClMem wvB                   = nullptr;
    ClMem whB                   = nullptr;
    ClMem rmB                   = nullptr;
    ClMem xB                    = nullptr;
    ClMem iB                    = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers(
            { { params.dst, params.activeCount * params.rows * sizeof(float), &dB }, { params.weightsVram, 1, &wvB },
                { params.weightsHost, 1, &whB }, { params.expertRemap, sizeof(std::int32_t), &rmB },
                { params.x, xTokens * params.cols * sizeof(float), &xB },
                { params.expertIds, params.activeCount * sizeof(std::uint32_t), &iB } });
        !ok)
        return ok;
    bool okArgs = detail::setArgs(m_lib.api(), kernel, 0, dB, wvB, whB, rmB, xB, iB, static_cast<ClUInt>(params.rows),
        static_cast<ClUInt>(params.cols), static_cast<ClUInt>(groupSize));
    if (okArgs && isSub4)
        okArgs = detail::setArgs(m_lib.api(), kernel, 9, static_cast<ClUInt>(params.weightType));
    if (!okArgs)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch2DWithLocal(kernel, params.rows * 32, params.activeCount, 32, 1);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::moeFusedSwiGluTiered(
    const compute::MoeFusedSwiGluTieredParams& params) noexcept
{
    if (params.expertRemap == compute::invalidBufferId) {
        return moeFusedSwiGlu({ params.dst, params.gateWeightsVram, params.upWeightsVram, params.weightType, params.x,
            params.expertIds, params.rows, params.cols, params.activeCount, params.topK });
    }
    if ((params.rows == 0) || (params.cols == 0) || (params.activeCount == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const bool isSub4     = isSub4IqType(params.weightType);
    const ClKernel kernel = isSub4 ? m_kMoeFusedSwiGluTieredIqSub4
                                   : selectTriQuantKernel(params.weightType, m_kMoeFusedSwiGluTieredQ4K,
                                         m_kMoeFusedSwiGluTieredQ5K, m_kMoeFusedSwiGluTieredIQ4XS);
    if (!(kernel != nullptr))
        return std::unexpected(compute::ErrorCode::NotSupported);
    if ((params.cols % 256) != 0)
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::size_t effTopK = (params.topK > 0) ? params.topK : params.activeCount;
    const std::size_t xTokens = (params.activeCount + effTopK - 1) / effTopK;
    ClMem dB                  = nullptr;
    ClMem gvB                 = nullptr;
    ClMem ghB                 = nullptr;
    ClMem uvB                 = nullptr;
    ClMem uhB                 = nullptr;
    ClMem rmB                 = nullptr;
    ClMem xB                  = nullptr;
    ClMem iB                  = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.dst, params.activeCount * params.rows * sizeof(float), &dB },
            { params.gateWeightsVram, 1, &gvB }, { params.gateWeightsHost, 1, &ghB }, { params.upWeightsVram, 1, &uvB },
            { params.upWeightsHost, 1, &uhB }, { params.expertRemap, sizeof(std::int32_t), &rmB },
            { params.x, xTokens * params.cols * sizeof(float), &xB },
            { params.expertIds, params.activeCount * sizeof(std::uint32_t), &iB } });
        !ok)
        return ok;
    const bool okArgs = isSub4
        ? detail::setArgs(m_lib.api(), kernel, 0, dB, gvB, ghB, uvB, uhB, rmB, xB, iB, static_cast<ClUInt>(params.rows),
              static_cast<ClUInt>(params.cols), static_cast<ClUInt>(effTopK), static_cast<ClUInt>(params.weightType))
        : detail::setArgs(m_lib.api(), kernel, 0, dB, gvB, ghB, uvB, uhB, rmB, xB, iB, static_cast<ClUInt>(params.rows),
              static_cast<ClUInt>(params.cols), static_cast<ClUInt>(effTopK));
    if (!okArgs)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch2DWithLocal(kernel, params.rows * 32, params.activeCount, 32, 1);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::moeBuildExpertSchedule(compute::BufferId expertOffsets,
    compute::BufferId sortedSlots, compute::BufferId expertIds, std::size_t activeCount,
    std::size_t numExperts) noexcept
{
    if ((activeCount == 0) || (numExperts == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> offBytes  = checkedMul(numExperts + 1, sizeof(std::uint32_t));
    const std::optional<std::size_t> slotBytes = checkedMul(activeCount, sizeof(std::uint32_t));
    if (!offBytes || !slotBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem offB  = nullptr;
    ClMem slotB = nullptr;
    ClMem idB   = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { expertOffsets, *offBytes, &offB },
            { sortedSlots, *slotBytes, &slotB }, { expertIds, *slotBytes, &idB } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kMoeBuildSchedule, 0, offB, slotB, idB, static_cast<ClUInt>(activeCount),
            static_cast<ClUInt>(numExperts)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1DWithLocal(m_kMoeBuildSchedule, 256, 256);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::moeGroupedFusedSwiGlu(
    const compute::MoeGroupedFusedSwiGluParams& params) noexcept
{
    if (!validGroupedMoeDims(params.rows, params.cols, params.numExperts, params.activeCount))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const bool isSub4 = isSub4IqType(params.weightType);
    const MoeGroupedKernels kernels { isSub4
            ? m_kMoeWmmaSwiGluIqSub4
            : selectTriQuantKernel(params.weightType, m_kMoeWmmaSwiGluQ4K, m_kMoeWmmaSwiGluQ5K, m_kMoeWmmaSwiGluIQ4XS),
        isSub4 ? m_kMoeDedupSwiGluIqSub4
               : selectTriQuantKernel(
                     params.weightType, m_kMoeDedupSwiGluQ4K, m_kMoeDedupSwiGluQ5K, m_kMoeDedupSwiGluIQ4XS) };
    const auto [selKernel, useDedup] = pickGroupedKernel(kernels, params.activeCount, params.numExperts * 2);
    if (!(selKernel != nullptr) || ((params.cols % 256) != 0)) {
        return moeFusedSwiGlu({ params.dst, params.gateWeights, params.upWeights, params.weightType, params.x,
            params.expertIds, params.rows, params.cols, params.activeCount, params.topK });
    }
    const std::size_t effTopK = (params.topK > 0) ? params.topK : params.activeCount;
    const std::size_t xTokens = (params.activeCount + effTopK - 1) / effTopK;
    const std::optional<std::pair<std::size_t, std::size_t>> sched
        = moeScheduleBytes(params.numExperts, params.activeCount);
    if (!sched)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem b[6] {};
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers(
            { { params.dst, params.activeCount * params.rows * sizeof(float), &b[0] }, { params.gateWeights, 1, &b[1] },
                { params.upWeights, 1, &b[2] }, { params.x, xTokens * params.cols * sizeof(float), &b[3] },
                { params.expertOffsets, sched->first, &b[4] }, { params.sortedSlots, sched->second, &b[5] } });
        !ok)
        return ok;
    const bool okArgs
        = detail::setArgs(m_lib.api(), selKernel, 0, b[0], b[1], b[2], b[3], b[4], b[5],
              static_cast<ClUInt>(params.rows), static_cast<ClUInt>(params.cols), static_cast<ClUInt>(effTopK))
        && maybeSetSub4Qtype(m_lib.api(), selKernel, 9, isSub4, params.weightType);
    if (!okArgs)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    const std::size_t rowGroups
        = useDedup ? dedupRowGroups(params.rows, params.numExperts, params.activeCount) : ((params.rows + 63) / 64);
    return launch2DWithLocal(selKernel, rowGroups * 128, params.numExperts, 128, 1);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::moeGroupedMatMul(
    const compute::MoeGroupedMatMulParams& params) noexcept
{
    if (!validGroupedMoeDims(params.rows, params.cols, params.numExperts, params.activeCount))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const bool isSub4 = isSub4IqType(params.weightType);
    const MoeGroupedKernels kernels { isSub4
            ? m_kMoeWmmaIqSub4
            : selectQuadQuantKernel(params.weightType, m_kMoeWmmaQ4K, m_kMoeWmmaQ5K, m_kMoeWmmaQ6K, m_kMoeWmmaIQ4XS),
        isSub4 ? m_kMoeDedupMatVecIqSub4
               : selectQuadQuantKernel(params.weightType, m_kMoeDedupMatVecQ4K, m_kMoeDedupMatVecQ5K,
                     m_kMoeDedupMatVecQ6K, m_kMoeDedupMatVecIQ4XS) };
    const std::size_t groupSize      = (params.xGroupSize > 0) ? params.xGroupSize : 1;
    const auto [selKernel, useDedup] = pickGroupedKernel(kernels, params.activeCount, params.numExperts);
    if (!(selKernel != nullptr) || ((params.cols % 256) != 0)) {
        return moeMatVec({ params.dst, params.weights, params.weightType, params.x, params.expertIds, params.rows,
            params.cols, params.activeCount, groupSize == 1, groupSize });
    }
    const std::size_t xTokens = (params.activeCount + groupSize - 1) / groupSize;
    const std::optional<std::pair<std::size_t, std::size_t>> sched
        = moeScheduleBytes(params.numExperts, params.activeCount);
    if (!sched)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem b[5] {};
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.dst, params.activeCount * params.rows * sizeof(float), &b[0] },
            { params.weights, 1, &b[1] }, { params.x, xTokens * params.cols * sizeof(float), &b[2] },
            { params.expertOffsets, sched->first, &b[3] }, { params.sortedSlots, sched->second, &b[4] } });
        !ok)
        return ok;
    const bool okArgs
        = detail::setArgs(m_lib.api(), selKernel, 0, b[0], b[1], b[2], b[3], b[4], static_cast<ClUInt>(params.rows),
              static_cast<ClUInt>(params.cols), static_cast<ClUInt>(groupSize))
        && maybeSetSub4Qtype(m_lib.api(), selKernel, 8, isSub4, params.weightType);
    if (!okArgs)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    const std::size_t rowGroups
        = useDedup ? dedupRowGroups(params.rows, params.numExperts, params.activeCount) : ((params.rows + 63) / 64);
    return launch2DWithLocal(selKernel, rowGroups * 128, params.numExperts, 128, 1);
}

} // namespace opencl
