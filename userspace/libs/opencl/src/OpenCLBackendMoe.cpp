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
/// @satisfies OCL-003-30
[[nodiscard]] bool isSub4IqType(gguf::TensorType weightType) noexcept
{
    return (weightType == gguf::TensorType::IQ2_XXS) || (weightType == gguf::TensorType::IQ2_XS)
        || (weightType == gguf::TensorType::IQ3_XXS) || (weightType == gguf::TensorType::IQ3_S)
        || (weightType == gguf::TensorType::IQ2_S) || (weightType == gguf::TensorType::IQ1_M);
}

/// @brief Returns `true` for small-block (`IQ4_NL` / `Q2_0`) MoE quantisation formats (`OCL-002-20`).
/// @param[in] weightType GGUF tensor quantisation type.
/// @return `true` for `IQ4_NL` (32-elem / 18 B) or `Q2_0` (64-elem / 18 B).
/// @throws None (noexcept).
/// @satisfies OCL-003-30
[[nodiscard]] bool isSmallQblockType(gguf::TensorType weightType) noexcept
{
    return (weightType == gguf::TensorType::IQ4_NL) || (weightType == gguf::TensorType::Q2_0);
}

/// @brief Pairs an OpenCL MoE kernel handle with its quantisation block element count.
/// @satisfies OCL-003-30
struct MoeKernelSpec {
    ClKernel kernel { nullptr }; ///< Selected OpenCL kernel handle.
    std::size_t blockElems { 256 }; ///< Required column alignment in elements.
};

/// @brief Pairs grouped WMMA and CSR-deduplicated kernels for one quantisation type.
/// @satisfies OCL-003-30
struct MoeGroupedKernels {
    ClKernel wmma { nullptr }; ///< Expert-grouped WMMA prefill kernel.
    ClKernel dedup { nullptr }; ///< Small-batch CSR-deduplicated kernel.
};

/// @brief Selects tiered MoE kernel handle and block alignment for `weightType` (`OCL-002-20`).
/// @param[in] weightType GGUF tensor quantisation type.
/// @param[in] qblock Small-block (`IQ4_NL`/`Q2_0`) tiered kernel handle.
/// @param[in] sub4 Sub-4-bit `IQ*` tiered kernel handle.
/// @param[in] fallback Pre-selected 256-element super-block kernel handle.
/// @return Selected kernel handle and column alignment in elements.
/// @throws None (noexcept).
/// @satisfies OCL-003-07
[[nodiscard]] MoeKernelSpec pickTieredMoeSpec(
    gguf::TensorType weightType, ClKernel qblock, ClKernel sub4, ClKernel fallback) noexcept
{
    if (isSmallQblockType(weightType)) {
        return { qblock, (weightType == gguf::TensorType::IQ4_NL) ? 32U : 64U };
    }
    return { isSub4IqType(weightType) ? sub4 : fallback, 256U };
}

/// @brief Selects grouped WMMA and CSR-deduplicated kernels for `weightType` (`OCL-002-20`, `OCL-005-27`).
/// @param[in] weightType GGUF tensor quantisation type.
/// @param[in] qblock Small-block (`IQ4_NL`/`Q2_0`) grouped kernel pair.
/// @param[in] sub4 Sub-4-bit `IQ*` grouped kernel pair.
/// @param[in] fallback Pre-selected 256-element super-block grouped kernel pair.
/// @param[in] cols Inner dimension (disables `IQ4_NL` WMMA when not divisible by `64`).
/// @return Selected grouped kernel pair.
/// @throws None (noexcept).
/// @satisfies OCL-003-07
[[nodiscard]] MoeGroupedKernels pickGroupedMoeKernels(gguf::TensorType weightType, const MoeGroupedKernels& qblock,
    const MoeGroupedKernels& sub4, const MoeGroupedKernels& fallback, std::size_t cols) noexcept
{
    MoeGroupedKernels res = isSmallQblockType(weightType) ? qblock : (isSub4IqType(weightType) ? sub4 : fallback);
    if ((weightType == gguf::TensorType::IQ4_NL) && ((cols % 64U) != 0U)) {
        res.wmma = nullptr;
    }
    return res;
}

/// @brief Computes required column alignment for grouped MoE matmul (`OCL-005-27`).
/// @param[in] weightType GGUF tensor quantisation type.
/// @param[in] useDedup `true` when CSR-deduplicated kernel is selected.
/// @return Required column multiple (`32`, `64`, or `256`).
/// @throws None (noexcept).
/// @satisfies OCL-005-27
[[nodiscard]] std::size_t groupedColAlign(gguf::TensorType weightType, bool useDedup) noexcept
{
    if (isSmallQblockType(weightType)) {
        return (useDedup && (weightType == gguf::TensorType::IQ4_NL)) ? 32U : 64U;
    }
    return 256U;
}

/// @brief Returns `true` when `weightType` passes its quantisation tag as an extra kernel argument.
/// @param[in] weightType GGUF tensor quantisation type.
/// @return `true` for sub-4-bit `IQ*`, `IQ4_NL`, or `Q2_0`.
/// @throws None (noexcept).
/// @satisfies OCL-003-07
[[nodiscard]] bool needsQtypeArg(gguf::TensorType weightType) noexcept
{
    return isSub4IqType(weightType) || isSmallQblockType(weightType);
}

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

/// @brief Computes global X launch size for 128-thread grouped MoE kernels (`OCL-005-28`).
/// @param[in] useDedup `true` for CSR-deduplicated kernels, `false` for WMMA kernels.
/// @param[in] rows Output row count.
/// @param[in] numExperts Total expert count.
/// @param[in] activeCount Active token-expert slot count.
/// @return Global work-items along dimension 0.
/// @throws None (noexcept).
/// @satisfies OCL-005-28
[[nodiscard]] std::size_t groupedLaunchGrid(
    bool useDedup, std::size_t rows, std::size_t numExperts, std::size_t activeCount) noexcept
{
    return (useDedup ? dedupRowGroups(rows, numExperts, activeCount) : ((rows + 63U) / 64U)) * 128U;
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
    ClKernel qblock { nullptr }; ///< Parametric small-block (`IQ4_NL` / `Q2_0`) MoE kernel.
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
    return isSub4IqType(weightType)
        ? MoeKernelSpec { table.iqSub4, 256 }
        : (isSmallQblockType(weightType)
                  ? MoeKernelSpec { table.qblock, (weightType == gguf::TensorType::IQ4_NL) ? 32U : 64U }
                  : MoeKernelSpec {});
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
    return (weightType == gguf::TensorType::Q5_K) ? q5k : ((weightType == gguf::TensorType::IQ4_XS) ? iq4 : nullptr);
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
/// @param[in] eightRow64 When `true`, launches 8 rows per 64-thread workgroup (4 rows/wave).
/// @param[in] rowGroups32 Workgroup count when launching 1 wave (`32` threads) per group.
/// @param[in] rows Output rows per expert.
/// @return Pair `{global0, local0}` for `launch2DWithLocal`.
/// @throws None (noexcept).
/// @satisfies OCL-003-18
[[nodiscard]] std::pair<std::size_t, std::size_t> moeRowLaunch1D(
    bool eightRow64, std::size_t rowGroups32, std::size_t rows) noexcept
{
    return eightRow64 ? std::pair<std::size_t, std::size_t> { ((rows + 7U) / 8U) * 64U, 64U }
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
        m_kMoeMatVecIQ4XS, m_kMoeMatVecIqSub4, m_kMoeMatVecQblock };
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
    const bool hasQtype         = isSub4IqType(params.weightType) || isSmallQblockType(params.weightType);

    const bool okArgs = detail::setArgs(m_lib.api(), launchKernel, 0, dB, wB, xB, iB, static_cast<ClUInt>(params.rows),
                            static_cast<ClUInt>(params.cols), static_cast<ClUInt>(groupSize))
        && maybeSetSub4Qtype(m_lib.api(), launchKernel, 7, hasQtype, params.weightType);
    if (!okArgs)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    const std::size_t rowGroups = moeMatVecRowGroups(
        params.rows, useSmallK, m_moeMatVecQ6KTwoRow && (params.weightType == gguf::TensorType::Q6_K));
    const std::pair<std::size_t, std::size_t> grid
        = moeRowLaunch1D(m_moeIqSub4FourRow && hasQtype, rowGroups, params.rows);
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
    const MoeKernelSpec spec = pickTieredMoeSpec(params.weightType, m_kMoeMatVecTieredQblock, m_kMoeMatVecTieredIqSub4,
        selectQuadQuantKernel(params.weightType, m_kMoeMatVecTieredQ4K, m_kMoeMatVecTieredQ5K, m_kMoeMatVecTieredQ6K,
            m_kMoeMatVecTieredIQ4XS));
    if (!(spec.kernel != nullptr))
        return std::unexpected(compute::ErrorCode::NotSupported);
    if ((params.cols % spec.blockElems) != 0)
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
    const bool hasQtype = needsQtypeArg(params.weightType);
    const bool okArgs
        = detail::setArgs(m_lib.api(), spec.kernel, 0, dB, wvB, whB, rmB, xB, iB, static_cast<ClUInt>(params.rows),
              static_cast<ClUInt>(params.cols), static_cast<ClUInt>(groupSize))
        && maybeSetSub4Qtype(m_lib.api(), spec.kernel, 9, hasQtype, params.weightType);
    if (!okArgs)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    const std::pair<std::size_t, std::size_t> grid
        = moeRowLaunch1D(m_moeIqSub4FourRow && hasQtype, params.rows, params.rows);
    return launch2DWithLocal(spec.kernel, grid.first, params.activeCount, grid.second, 1U);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::moeFusedSwiGluTiered(
    const compute::MoeFusedSwiGluTieredParams& params) noexcept
{
    if (params.expertRemap == compute::invalidBufferId) {
        return moeFusedSwiGlu({ params.dst, params.gateWeightsVram, params.upWeightsVram, params.weightType, params.x,
            params.expertIds, params.rows, params.cols, params.activeCount, params.topK });
    }
    if (!validMoeDims(params.rows, params.cols, params.activeCount))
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
    const bool okArgs
        = detail::setArgs(m_lib.api(), kernel, 0, dB, gvB, ghB, uvB, uhB, rmB, xB, iB, static_cast<ClUInt>(params.rows),
              static_cast<ClUInt>(params.cols), static_cast<ClUInt>(effTopK))
        && maybeSetSub4Qtype(m_lib.api(), kernel, 11, isSub4, params.weightType);
    if (!okArgs)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    const std::pair<std::size_t, std::size_t> grid
        = moeRowLaunch1D(m_moeIqSub4FourRow && isSub4, params.rows, params.rows);
    return launch2DWithLocal(kernel, grid.first, params.activeCount, grid.second, 1U);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::moeBuildExpertSchedule(compute::BufferId expertOffsets,
    compute::BufferId sortedSlots, compute::BufferId expertIds, std::size_t activeCount,
    std::size_t numExperts) noexcept
{
    if ((activeCount == 0) || (numExperts == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::pair<std::size_t, std::size_t>> sched = moeScheduleBytes(numExperts, activeCount);
    if (!sched)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem offB  = nullptr;
    ClMem slotB = nullptr;
    ClMem idB   = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { expertOffsets, sched->first, &offB },
            { sortedSlots, sched->second, &slotB }, { expertIds, sched->second, &idB } });
        !ok)
        return ok;
    if (!detail::setArgs(m_lib.api(), m_kMoeBuildSchedule, 0, offB, slotB, idB, static_cast<ClUInt>(activeCount),
            static_cast<ClUInt>(numExperts)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch1DWithLocal(m_kMoeBuildSchedule, 256, 256);
}

/// @brief Optional tiered host/remap arguments for grouped MoE kernels (`OCL-005-28`).
/// @satisfies OCL-005-28
struct TieredGroupedHandles {
    ClMem host0 { nullptr }; ///< Host-mapped weights (or gate weights for SwiGLU).
    ClMem host1 { nullptr }; ///< Host-mapped up weights for SwiGLU.
    ClMem remap { nullptr }; ///< Expert remap table (`int32_t[numExperts]`).
    ClUInt mode { 0U }; ///< `1` when remap is active, `0` otherwise.
};

/// @brief Binds optional tiered arguments on a grouped MoE kernel (`OCL-005-28`).
/// @param[in] api Resolved OpenCL API table.
/// @param[in] kernel Target grouped MoE kernel handle.
/// @param[in] tailIdx Starting kernel argument index for tiered parameters.
/// @param[in] th Resolved host and remap buffer handles.
/// @param[in] isSwiGlu `true` for SwiGLU (`gate_host, up_host, remap, mode`), `false` for matmul.
/// @return `true` when all arguments are bound.
/// @throws None (noexcept).
/// @satisfies OCL-005-28
[[nodiscard]] bool bindTieredGroupedTail(
    const ApiTable& api, ClKernel kernel, unsigned int tailIdx, const TieredGroupedHandles& th, bool isSwiGlu) noexcept
{
    return isSwiGlu ? detail::setArgs(api, kernel, tailIdx, th.host0, th.host1, th.remap, th.mode)
                    : detail::setArgs(api, kernel, tailIdx, th.host0, th.remap, th.mode);
}

/// @brief Dispatches non-grouped fallback for `moeGroupedFusedSwiGlu` (`OCL-005-28`).
/// @param[in,out] backend Active `OpenCLBackend`.
/// @param[in] params Grouped fused SwiGLU parameters.
/// @param[in] isTiered `true` when `params.expertRemap` is valid.
/// @return Empty expected on success, or `ErrorCode`.
/// @throws None (noexcept).
/// @satisfies OCL-005-28
[[nodiscard]] std::expected<void, compute::ErrorCode> fallbackGroupedSwiGlu(
    OpenCLBackend& backend, const compute::MoeGroupedFusedSwiGluParams& params, bool isTiered) noexcept
{
    return isTiered ? backend.moeFusedSwiGluTiered({ params.dst, params.gateWeights, params.gateWeightsHost,
                          params.upWeights, params.upWeightsHost, params.expertRemap, params.weightType, params.x,
                          params.expertIds, params.rows, params.cols, params.activeCount, params.topK })
                    : backend.moeFusedSwiGlu({ params.dst, params.gateWeights, params.upWeights, params.weightType,
                          params.x, params.expertIds, params.rows, params.cols, params.activeCount, params.topK });
}

/// @brief Dispatches non-grouped fallback for `moeGroupedMatMul` (`OCL-005-28`).
/// @param[in,out] backend Active `OpenCLBackend`.
/// @param[in] params Grouped MoE matrix multiplication parameters.
/// @param[in] groupSize Resolved input vector group size.
/// @param[in] isTiered `true` when `params.expertRemap` is valid.
/// @return Empty expected on success, or `ErrorCode`.
/// @throws None (noexcept).
/// @satisfies OCL-005-28
[[nodiscard]] std::expected<void, compute::ErrorCode> fallbackGroupedMatMul(OpenCLBackend& backend,
    const compute::MoeGroupedMatMulParams& params, std::size_t groupSize, bool isTiered) noexcept
{
    return isTiered ? backend.moeMatVecTiered({ params.dst, params.weights, params.weightsHost, params.expertRemap,
                          params.weightType, params.x, params.expertIds, params.rows, params.cols, params.activeCount,
                          groupSize == 1, groupSize })
                    : backend.moeMatVec({ params.dst, params.weights, params.weightType, params.x, params.expertIds,
                          params.rows, params.cols, params.activeCount, groupSize == 1, groupSize });
}

/// @brief Validates optional tiered host and remap handles for grouped MoE kernels (`OCL-005-28`).
/// @tparam RequireFn Callable `(compute::BufferId, std::size_t) -> std::expected<ClMem, compute::ErrorCode>`.
/// @param[in] requireFn Buffer lookup callback bound to `OpenCLBackend::requireBuffer`.
/// @param[in] ids Host and remap buffer IDs `{host0, host1, remap}`.
/// @param[in] numExperts Total expert count defining remap table length.
/// @param[in,out] th Output handles updated on tiered mode.
/// @return Empty expected on success, or `ErrorCode`.
/// @throws None (noexcept).
/// @satisfies OCL-005-28
template <typename RequireFn>
[[nodiscard]] std::expected<void, compute::ErrorCode> resolveTieredHandles(const RequireFn& requireFn,
    std::array<compute::BufferId, 3> ids, std::size_t numExperts, TieredGroupedHandles& th) noexcept
{
    if (ids[2] == compute::invalidBufferId)
        return {};
    const std::optional<std::size_t> rmBytes = checkedMul(numExperts, sizeof(std::int32_t));
    if (!rmBytes.has_value())
        return std::unexpected(compute::ErrorCode::InvalidSize);
    const std::expected<ClMem, compute::ErrorCode> h0 = requireFn(ids[0], 1U);
    const std::expected<ClMem, compute::ErrorCode> rm = requireFn(ids[2], *rmBytes);
    if ((!h0.has_value()) || (!rm.has_value()))
        return std::unexpected(h0.has_value() ? rm.error() : h0.error());
    th.host0 = *h0;
    th.remap = *rm;
    if (ids[1] != compute::invalidBufferId) {
        const std::expected<ClMem, compute::ErrorCode> h1 = requireFn(ids[1], 1U);
        if (!h1.has_value())
            return std::unexpected(h1.error());
        th.host1 = *h1;
    }
    th.mode = 1U;
    return {};
}

/// @brief Optional byte sizes `(offsetsBytes, slotsBytes)` for CSR expert scheduling (`OCL-005-27`).
using GroupedSchedOpt = std::optional<std::pair<std::size_t, std::size_t>>;
/// @brief Expected void status returned by grouped MoE dispatch helpers (`OCL-005-27`).
using GroupedExpVoid = std::expected<void, compute::ErrorCode>;

std::expected<void, compute::ErrorCode> OpenCLBackend::moeGroupedFusedSwiGlu(
    const compute::MoeGroupedFusedSwiGluParams& params) noexcept
{
    if (!validGroupedMoeDims(params.rows, params.cols, params.numExperts, params.activeCount))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const bool isSub4                = isSub4IqType(params.weightType);
    const bool isTiered              = (params.expertRemap != compute::invalidBufferId);
    const MoeGroupedKernels kernels  = isSub4
        ? MoeGroupedKernels { m_kMoeWmmaSwiGluIqSub4, m_kMoeDedupSwiGluIqSub4 }
        : MoeGroupedKernels { selectTriQuantKernel(
                                  params.weightType, m_kMoeWmmaSwiGluQ4K, m_kMoeWmmaSwiGluQ5K, m_kMoeWmmaSwiGluIQ4XS),
              selectTriQuantKernel(
                  params.weightType, m_kMoeDedupSwiGluQ4K, m_kMoeDedupSwiGluQ5K, m_kMoeDedupSwiGluIQ4XS) };
    const auto [selKernel, useDedup] = pickGroupedKernel(kernels, params.activeCount, params.numExperts * 2U);
    if ((!(selKernel != nullptr)) || ((params.cols % 256U) != 0U))
        return fallbackGroupedSwiGlu(*this, params, isTiered);
    const std::size_t effTopK   = (params.topK > 0U) ? params.topK : params.activeCount;
    const std::size_t xTokens   = (params.activeCount + effTopK - 1U) / effTopK;
    const GroupedSchedOpt sched = moeScheduleBytes(params.numExperts, params.activeCount);
    if (!sched)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem b[6] {};
    const GroupedExpVoid ok = requireBuffers(
        { { params.dst, params.activeCount * params.rows * sizeof(float), &b[0] }, { params.gateWeights, 1, &b[1] },
            { params.upWeights, 1, &b[2] }, { params.x, xTokens * params.cols * sizeof(float), &b[3] },
            { params.expertOffsets, sched->first, &b[4] }, { params.sortedSlots, sched->second, &b[5] } });
    if (!ok)
        return ok;
    TieredGroupedHandles th { b[1], b[2], b[4], 0U };
    const auto reqFn        = [this](compute::BufferId id, std::size_t n) noexcept { return requireBuffer(id, n); };
    const GroupedExpVoid tr = resolveTieredHandles(
        reqFn, { params.gateWeightsHost, params.upWeightsHost, params.expertRemap }, params.numExperts, th);
    if (!tr)
        return tr;
    const unsigned int tailIdx = 9U + static_cast<unsigned int>(isSub4);
    const bool okArgs
        = detail::setArgs(m_lib.api(), selKernel, 0, b[0], b[1], b[2], b[3], b[4], b[5],
              static_cast<ClUInt>(params.rows), static_cast<ClUInt>(params.cols), static_cast<ClUInt>(effTopK))
        && maybeSetSub4Qtype(m_lib.api(), selKernel, 9, isSub4, params.weightType)
        && bindTieredGroupedTail(m_lib.api(), selKernel, tailIdx, th, true);
    if (!okArgs)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    const std::size_t g0 = groupedLaunchGrid(useDedup, params.rows, params.numExperts, params.activeCount);
    return launch2DWithLocal(selKernel, g0, params.numExperts, 128U, 1U);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::moeGroupedMatMul(
    const compute::MoeGroupedMatMulParams& params) noexcept
{
    if (!validGroupedMoeDims(params.rows, params.cols, params.numExperts, params.activeCount))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const MoeGroupedKernels kernels
        = pickGroupedMoeKernels(params.weightType, MoeGroupedKernels { m_kMoeWmmaQblock, m_kMoeDedupMatVecQblock },
            MoeGroupedKernels { m_kMoeWmmaIqSub4, m_kMoeDedupMatVecIqSub4 },
            MoeGroupedKernels {
                selectQuadQuantKernel(params.weightType, m_kMoeWmmaQ4K, m_kMoeWmmaQ5K, m_kMoeWmmaQ6K, m_kMoeWmmaIQ4XS),
                selectQuadQuantKernel(params.weightType, m_kMoeDedupMatVecQ4K, m_kMoeDedupMatVecQ5K,
                    m_kMoeDedupMatVecQ6K, m_kMoeDedupMatVecIQ4XS) },
            params.cols);
    const std::size_t groupSize      = (params.xGroupSize > 0U) ? params.xGroupSize : 1U;
    const auto [selKernel, useDedup] = pickGroupedKernel(kernels, params.activeCount, params.numExperts);
    if ((!(selKernel != nullptr)) || ((params.cols % groupedColAlign(params.weightType, useDedup)) != 0U))
        return fallbackGroupedMatMul(*this, params, groupSize, params.expertRemap != compute::invalidBufferId);
    const std::size_t xTokens   = (params.activeCount + groupSize - 1U) / groupSize;
    const GroupedSchedOpt sched = moeScheduleBytes(params.numExperts, params.activeCount);
    if (!sched)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem b[5] {};
    const GroupedExpVoid ok = requireBuffers({ { params.dst, params.activeCount * params.rows * sizeof(float), &b[0] },
        { params.weights, 1, &b[1] }, { params.x, xTokens * params.cols * sizeof(float), &b[2] },
        { params.expertOffsets, sched->first, &b[3] }, { params.sortedSlots, sched->second, &b[4] } });
    if (!ok)
        return ok;
    TieredGroupedHandles th { b[1], nullptr, b[3], 0U };
    const auto reqFn        = [this](compute::BufferId id, std::size_t n) noexcept { return requireBuffer(id, n); };
    const GroupedExpVoid tr = resolveTieredHandles(
        reqFn, { params.weightsHost, compute::invalidBufferId, params.expertRemap }, params.numExperts, th);
    if (!tr)
        return tr;
    const bool hasQtype        = needsQtypeArg(params.weightType);
    const unsigned int tailIdx = 8U + static_cast<unsigned int>(hasQtype);
    const bool okArgs
        = detail::setArgs(m_lib.api(), selKernel, 0, b[0], b[1], b[2], b[3], b[4], static_cast<ClUInt>(params.rows),
              static_cast<ClUInt>(params.cols), static_cast<ClUInt>(groupSize))
        && maybeSetSub4Qtype(m_lib.api(), selKernel, 8, hasQtype, params.weightType)
        && bindTieredGroupedTail(m_lib.api(), selKernel, tailIdx, th, false);
    if (!okArgs)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    const std::size_t g0 = groupedLaunchGrid(useDedup, params.rows, params.numExperts, params.activeCount);
    return launch2DWithLocal(selKernel, g0, params.numExperts, 128U, 1U);
}

} // namespace opencl
