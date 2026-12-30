// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / OCL-001, OCL-002, OCL-003.
#include "OpenCLBackendInternal.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace opencl {

using detail::BufferSpec;
using detail::checkedMul;
using detail::floatBytes;

namespace {

/// @brief Computes overflow-checked byte size for a quantised weight matrix.
/// @param[in] rows Output row count.
/// @param[in] cols Input column count (must be divisible by `blockElems`).
/// @param[in] blockElems Elements per quantisation block.
/// @param[in] blockBytes Byte size of one quantisation block.
/// @return Required weight byte size, or `std::nullopt` on overflow.
/// @throws None (noexcept).
/// @satisfies OCL-003-06
[[nodiscard]] std::optional<std::size_t> quantWeightBytes(
    std::size_t rows, std::size_t cols, std::size_t blockElems, std::size_t blockBytes) noexcept
{
    const std::optional<std::size_t> blocks = checkedMul(rows, cols / blockElems);
    if (!blocks)
        return std::nullopt;
    return checkedMul(*blocks, blockBytes);
}

/// @brief Computes overflow-checked byte size for a 2D float matrix (`rows * cols * sizeof(float)`).
/// @param[in] rows Row count.
/// @param[in] cols Column count.
/// @return Required byte size, or `std::nullopt` on overflow.
/// @throws None (noexcept).
/// @satisfies OCL-003-06
[[nodiscard]] std::optional<std::size_t> floatMatrixBytes(std::size_t rows, std::size_t cols) noexcept
{
    const std::optional<std::size_t> elems = checkedMul(rows, cols);
    if (!elems)
        return std::nullopt;
    return floatBytes(*elems);
}

/// @brief Groups the small-batch, WMMA, and generic kernel handles for a quantised GEMM.
/// @satisfies OCL-003-06
struct QuantMatMatKernels {
    ClKernel small { nullptr }; ///< Wave32 small-batch kernel (`batch <= 4`).
    ClKernel wmma { nullptr }; ///< Native 16x16x16 WMMA prefill kernel.
    ClKernel generic { nullptr }; ///< Portable OpenCL 1.2 tiled GEMM kernel.
};

/// @brief Checks whether three optional byte sizes all have values.
/// @param[in] a First optional byte count.
/// @param[in] b Second optional byte count.
/// @param[in] c Third optional byte count.
/// @return `true` when all three optionals hold values.
/// @throws None (noexcept).
/// @satisfies OCL-003-06
[[nodiscard]] bool allSizesValid(
    std::optional<std::size_t> a, std::optional<std::size_t> b, std::optional<std::size_t> c) noexcept
{
    return a.has_value() && b.has_value() && c.has_value();
}

/// @brief Dispatches a 6-argument `MatMat` kernel (`dst, weights, mat, rows, cols, batch`).
/// @param[in] api Resolved OpenCL API table.
/// @param[in] kernel Target OpenCL kernel handle.
/// @param[in] bufs Three resolved device buffer handles (`dst`, `weights`, `mat`).
/// @param[in] params Matrix dimensions.
/// @return `true` when every kernel argument binds cleanly.
/// @throws None (noexcept).
/// @satisfies OCL-003-06
[[nodiscard]] bool bindMatMatArgs(
    const ApiTable& api, ClKernel kernel, std::span<const ClMem, 3> bufs, const compute::MatMatParams& params) noexcept
{
    return detail::setArgs(api, kernel, 0, bufs[0], bufs[1], bufs[2], static_cast<ClUInt>(params.rows),
        static_cast<ClUInt>(params.cols), static_cast<ClUInt>(params.batch));
}

/// @brief Dispatches a quantised `MatMat` across small-batch, WMMA, or generic kernels.
/// @param[in] api Resolved OpenCL API table.
/// @param[in] queue Active command queue.
/// @param[in] kernels Available kernel variants for this quantisation format.
/// @param[in] bufs Resolved `[dst, weights, mat]` handles.
/// @param[in] params Matrix dimensions.
/// @return Empty expected on success, or `compute::ErrorCode::BackendFailure`.
/// @throws None (noexcept).
/// @satisfies OCL-003-06
[[nodiscard]] std::expected<void, compute::ErrorCode> dispatchQuantMatMat(const ApiTable& api, ClCommandQueue queue,
    const QuantMatMatKernels& kernels, std::span<const ClMem, 3> bufs, const compute::MatMatParams& params) noexcept
{
    if ((kernels.small != nullptr) && (params.batch <= 4)) {
        if (!bindMatMatArgs(api, kernels.small, bufs, params))
            return std::unexpected(compute::ErrorCode::BackendFailure);
        const std::size_t global = params.rows * 32;
        const std::size_t local  = 32;
        if (api.enqueueNDRangeKernel(queue, kernels.small, 1, nullptr, &global, &local, 0, nullptr, nullptr)
            != clSuccess)
            return std::unexpected(compute::ErrorCode::BackendFailure);
        return {};
    }
    const bool useWmma = kernels.wmma != nullptr;
    const ClKernel k   = useWmma ? kernels.wmma : kernels.generic;
    if (!bindMatMatArgs(api, k, bufs, params))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    const std::size_t batchTile = static_cast<unsigned long>(useWmma ? 64 : 32);
    const std::size_t global[2] { detail::ceilDiv(params.rows, 64U) * 128U, detail::ceilDiv(params.batch, batchTile) };
    const std::size_t local[2] { 128, 1 };
    if (api.enqueueNDRangeKernel(queue, k, 2, nullptr, global, local, 0, nullptr, nullptr) != clSuccess)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return {};
}

/// @brief Matrix-vector dimensions bundled for Wave32 dispatch.
/// @satisfies OCL-003-06
struct MatVecDims {
    /// @brief Output row count.
    std::size_t rows;
    /// @brief Input column count.
    std::size_t cols;
    /// @brief When `true`, launches 2 rows/wave with 2 waves (`64` threads) per workgroup.
    bool twoRow64 { false };
};

/// @brief Dispatches a single quantised Wave32 `MatVec` kernel.
/// @param[in] api Resolved OpenCL API table.
/// @param[in] queue Active command queue.
/// @param[in] kernel Target OpenCL kernel handle.
/// @param[in] bufs Resolved `[dst, weights, vec]` handles.
/// @param[in] dims Matrix row/column counts and launch mode.
/// @return Empty expected on success, or `compute::ErrorCode::BackendFailure`.
/// @throws None (noexcept).
/// @satisfies OCL-003-06
[[nodiscard]] std::expected<void, compute::ErrorCode> dispatchWave32MatVec(const ApiTable& api, ClCommandQueue queue,
    ClKernel kernel, std::span<const ClMem, 3> bufs, MatVecDims dims) noexcept
{
    if (!detail::setArgs(
            api, kernel, 0, bufs[0], bufs[1], bufs[2], static_cast<ClUInt>(dims.rows), static_cast<ClUInt>(dims.cols)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    const std::size_t global = dims.twoRow64 ? (((dims.rows + 3U) / 4U) * 64U) : (dims.rows * 32U);
    const std::size_t local  = dims.twoRow64 ? 64U : 32U;
    if (api.enqueueNDRangeKernel(queue, kernel, 1, nullptr, &global, &local, 0, nullptr, nullptr) != clSuccess)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return {};
}

/// @brief Dispatches a quantised Wave32 fused SwiGLU kernel.
/// @param[in] api Resolved OpenCL API table.
/// @param[in] queue Active command queue.
/// @param[in] kernel Target OpenCL kernel handle.
/// @param[in] bufs Resolved `[dst, gate, up, vec]` handles.
/// @param[in] params Fused SwiGLU dimensions.
/// @return Empty expected on success, or `compute::ErrorCode::BackendFailure`.
/// @throws None (noexcept).
/// @satisfies OCL-003-17
[[nodiscard]] std::expected<void, compute::ErrorCode> dispatchFusedSwiGlu(const ApiTable& api, ClCommandQueue queue,
    ClKernel kernel, std::span<const ClMem, 4> bufs, const compute::FusedSwiGluParams& params) noexcept
{
    if (!detail::setArgs(api, kernel, 0, bufs[0], bufs[1], bufs[2], bufs[3], static_cast<ClUInt>(params.rows),
            static_cast<ClUInt>(params.cols)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    const std::size_t global = params.rows * 32;
    const std::size_t local  = 32;
    if (api.enqueueNDRangeKernel(queue, kernel, 1, nullptr, &global, &local, 0, nullptr, nullptr) != clSuccess)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return {};
}

/// @brief Checks whether `params` has valid non-zero matrix dimensions and column alignment.
/// @param[in] params Matrix multiplication parameters.
/// @param[in] colAlign Required column alignment in elements (`1`, `32`, or `256`).
/// @return `true` when all dimensions are non-zero and `cols` is aligned.
/// @throws None (noexcept).
/// @satisfies OCL-003-17
[[nodiscard]] bool validMatMatShape(const compute::MatMatParams& params, std::size_t colAlign = 1) noexcept
{
    return (params.rows != 0) && (params.cols != 0) && (params.batch != 0) && ((params.cols % colAlign) == 0);
}

/// @brief Select a direct packed matrix-vector kernel after buffer validation.
/// @details Only the `gfx1200` registry provides the specialised slots (`OCL-003-23`, OpenCL 1.2 section 5.8).
/// @param[in] standardKernel Default kernel for this device.
/// @param[in] outputKernel Optional paired output kernel.
/// @param[in] tallKernel Optional attention and recurrent kernel.
/// @param[in] dims Validated matrix dimensions.
/// @param[in] useTall Whether the profile and dimensions permit independent waves.
/// @return The matching specialised kernel or the default kernel.
/// @throws None (noexcept).
/// @satisfies OCL-003-23
[[nodiscard]] ClKernel directQ80Kernel(
    ClKernel standardKernel, ClKernel outputKernel, ClKernel tallKernel, MatVecDims dims, bool useTall) noexcept
{
    if (useTall)
        return tallKernel;
    if (detail::usePairedQ80(dims.rows, dims.cols, outputKernel != nullptr))
        return outputKernel;
    return standardKernel;
}

/// @brief Computes workgroup global size for Wave32 Q8_0 row dispatch.
/// @param[in] rows Output row count.
/// @param[in] cols Input column count.
/// @param[in] twoRow Whether the Wave32 multi-row override is active.
/// @return Global work-item count (multiple of 32).
/// @throws None (noexcept).
/// @satisfies OCL-003-17
[[nodiscard]] std::size_t q80Wave32GlobalSize(std::size_t rows, std::size_t cols, bool twoRow) noexcept
{
    if (!twoRow)
        return rows * 32;
    const std::size_t rowsPerWave = static_cast<unsigned long>(((cols == 512) && (rows >= 1024)) ? 4 : 2);
    return detail::ceilDiv(rows, rowsPerWave) * 32U;
}

/// @brief Launches a 2D Q8_0 `MatMat` kernel for either WMMA or generic layout.
/// @param[in] api Resolved OpenCL API table.
/// @param[in] queue Active command queue.
/// @param[in] kernel Selected WMMA or generic kernel handle.
/// @param[in] useWmma True to configure 64x64 WMMA workgroups.
/// @param[in] params Matrix dimensions.
/// @return Empty expected on success, or `compute::ErrorCode::BackendFailure`.
/// @throws None (noexcept).
/// @satisfies OCL-003-17
[[nodiscard]] std::expected<void, compute::ErrorCode> launchQ80MatMat2D(const ApiTable& api, ClCommandQueue queue,
    ClKernel kernel, bool useWmma, const compute::MatMatParams& params) noexcept
{
    const std::size_t global[2] { useWmma ? (((params.rows + 63) / 64) * 128) : (params.rows * 32),
        useWmma ? ((params.batch + 63) / 64) : params.batch };
    const std::size_t local[2] { useWmma ? std::size_t { 128 } : std::size_t { 32 }, 1 };
    if (api.enqueueNDRangeKernel(queue, kernel, 2, nullptr, global, local, 0, nullptr, nullptr) != clSuccess)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return {};
}

/// @brief Dispatches Q8_0 `MatMat` across small-batch, WMMA, or generic kernels.
/// @param[in] api Resolved OpenCL API table.
/// @param[in] queue Active command queue.
/// @param[in] kernels Available Q8_0 `MatMat` kernel variants.
/// @param[in] bufs Resolved `[dst, weights, mat]` handles.
/// @param[in] params Matrix dimensions.
/// @return Empty expected on success, or `compute::ErrorCode::BackendFailure`.
/// @throws None (noexcept).
/// @satisfies OCL-003-17
[[nodiscard]] std::expected<void, compute::ErrorCode> dispatchQ80MatMat(const ApiTable& api, ClCommandQueue queue,
    const QuantMatMatKernels& kernels, std::span<const ClMem, 3> bufs, const compute::MatMatParams& params) noexcept
{
    const bool useWmma = (kernels.wmma != nullptr) && (params.batch >= 16) && ((params.cols % 64) == 0);
    if ((kernels.small != nullptr) && !useWmma) {
        if (!bindMatMatArgs(api, kernels.small, bufs, params))
            return std::unexpected(compute::ErrorCode::BackendFailure);
        const std::size_t global = params.rows * 32;
        const std::size_t local  = 32;
        if (api.enqueueNDRangeKernel(queue, kernels.small, 1, nullptr, &global, &local, 0, nullptr, nullptr)
            != clSuccess)
            return std::unexpected(compute::ErrorCode::BackendFailure);
        return {};
    }
    const ClKernel k = useWmma ? kernels.wmma : kernels.generic;
    if (!bindMatMatArgs(api, k, bufs, params))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launchQ80MatMat2D(api, queue, k, useWmma, params);
}

} // namespace

/// @brief Select the two-row output or vocabulary kernel after buffer validation.
/// @details `OCL-003-23` limits this path to complete row pairs on gfx1200 (OpenCL 1.2 section 5.8).
/// @param[in] rows Output rows on this device.
/// @param[in] cols Input column count.
/// @param[in] available Whether the profile supplies the paired kernel.
/// @return True for the output projection or either vocabulary partition.
/// @throws None (noexcept).
/// @satisfies OCL-003-23
bool detail::usePairedQ80(std::size_t rows, std::size_t cols, bool available) noexcept
{
    const bool output     = (rows == 2048U) && (cols == 4096U);
    const bool vocabulary = ((rows == 99328U) || (rows == 124160U) || (rows == 148992U)) && (cols == 2048U);
    return available && (output || vocabulary);
}

/// @brief Select the tall matrix path after buffer validation.
/// @details The same predicate controls kernel selection and the two-wave launch (OCL-003-23, OpenCL 1.2 section 5.8).
/// @param[in] rows Output row count.
/// @param[in] cols Input column count.
/// @param[in] available Whether the profile supplies the dedicated kernel.
/// @return True for a supported attention or recurrent matrix.
/// @throws None (noexcept).
/// @satisfies OCL-003-23
bool detail::useTallQ80(std::size_t rows, std::size_t cols, bool available) noexcept
{
    return available && (cols == 2048U) && ((rows == 8192U) || (rows == 12288U));
}

std::expected<void, compute::ErrorCode> OpenCLBackend::matVecF16(compute::BufferId dst, compute::BufferId f16Weights,
    compute::BufferId vec, std::size_t rows, std::size_t cols) noexcept
{
    if ((rows == 0) || (cols == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    ClMem dB                                         = nullptr;
    ClMem wB                                         = nullptr;
    ClMem vB                                         = nullptr;
    const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { dst, rows * sizeof(float), &dB },
        { f16Weights, rows * cols * sizeof(std::uint16_t), &wB }, { vec, cols * sizeof(float), &vB } });
    if (!ok)
        return ok;
    const ApiTable& api = m_lib.api();
    if (!detail::setArgs(api, m_kMatVecF16, 0, dB, wB, vB, static_cast<ClUInt>(rows), static_cast<ClUInt>(cols)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    if (m_matVecF16Wave32)
        return launch1DWithLocal(m_kMatVecF16, ((rows + 3U) / 4U) * 128U, 128U);
    return launch1D(m_kMatVecF16, rows);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::matMatF16(const compute::MatMatParams& params) noexcept
{
    if (!validMatMatShape(params))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    ClMem bufs[3] { nullptr, nullptr, nullptr };
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.dst, params.batch * params.rows * sizeof(float), &bufs[0] },
            { params.weights, params.rows * params.cols * sizeof(std::uint16_t), &bufs[1] },
            { params.mat, params.batch * params.cols * sizeof(float), &bufs[2] } });
        !ok)
        return ok;
    const ApiTable& api = m_lib.api();
    if ((m_kMatMatSmallF16 != nullptr) && (params.batch >= 2) && (params.batch <= 4)) {
        if (!bindMatMatArgs(api, m_kMatMatSmallF16, bufs, params))
            return std::unexpected(compute::ErrorCode::BackendFailure);
        return launch1DWithLocal(m_kMatMatSmallF16, params.rows * 32, 32);
    }
    const bool useWmma = (m_kMatMatWmmaF16 != nullptr) && (params.batch >= 16) && ((params.cols % 16) == 0);
    const ClKernel k   = useWmma ? m_kMatMatWmmaF16 : m_kMatMatF16;
    if (!bindMatMatArgs(api, k, bufs, params))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    const std::size_t batchTile = static_cast<unsigned long>(useWmma ? 64 : 32);
    return launch2DWithLocal(
        k, detail::ceilDiv(params.rows, 64U) * 128U, detail::ceilDiv(params.batch, batchTile), 128, 1);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::matVecF32(compute::BufferId dst, compute::BufferId weights,
    compute::BufferId vec, std::size_t rows, std::size_t cols) noexcept
{
    if ((rows == 0) || (cols == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> dBytes = floatBytes(rows);
    const std::optional<std::size_t> wBytes = floatMatrixBytes(rows, cols);
    const std::optional<std::size_t> vBytes = floatBytes(cols);
    if (!allSizesValid(dBytes, wBytes, vBytes))
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem dBuf = nullptr;
    ClMem wBuf = nullptr;
    ClMem vBuf = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { dst, *dBytes, &dBuf }, { weights, *wBytes, &wBuf }, { vec, *vBytes, &vBuf } });
        !ok)
        return ok;
    const bool useSplitK = m_matVecF32Wave32 && (rows < 64) && (m_kMatVecF32SplitK != nullptr);
    const ClKernel k     = useSplitK ? m_kMatVecF32SplitK : m_kMatVecF32;
    // OCL-003-24. Keep alternating kernel argument lists independent.
    detail::DecodeBindings::Projection& bindings = useSplitK ? m_decodeBindings.small : m_decodeBindings.dense;
    if (!bindings.bind(m_lib.api(), k, dBuf, wBuf, vBuf, static_cast<ClUInt>(rows), static_cast<ClUInt>(cols)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    const std::size_t local = static_cast<unsigned long>((m_matVecF32Wave32 && !useSplitK) ? 32 : 128);
    return launch1DWithLocal(k, rows * local, local);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::matVecQ4K(compute::BufferId dst, compute::BufferId q4kWeights,
    compute::BufferId vec, std::size_t rows, std::size_t cols) noexcept
{
    if ((rows == 0) || (cols == 0) || ((cols % 256) != 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> wBytes = quantWeightBytes(rows, cols, 256, 144);
    const std::optional<std::size_t> dBytes = floatBytes(rows);
    const std::optional<std::size_t> vBytes = floatBytes(cols);
    if (!allSizesValid(wBytes, dBytes, vBytes))
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem bufs[3] { nullptr, nullptr, nullptr };
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { dst, *dBytes, &bufs[0] }, { q4kWeights, *wBytes, &bufs[1] }, { vec, *vBytes, &bufs[2] } });
        !ok)
        return ok;
    return dispatchWave32MatVec(m_lib.api(), m_queue, m_kMatVecQ4K, bufs, MatVecDims { rows, cols, m_matVecF16Wave32 });
}

std::expected<void, compute::ErrorCode> OpenCLBackend::matVecQ5K(compute::BufferId dst, compute::BufferId q5kWeights,
    compute::BufferId vec, std::size_t rows, std::size_t cols) noexcept
{
    if ((rows == 0) || (cols == 0) || ((cols % 256) != 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> wBytes = quantWeightBytes(rows, cols, 256, 176);
    const std::optional<std::size_t> dBytes = floatBytes(rows);
    const std::optional<std::size_t> vBytes = floatBytes(cols);
    if (!allSizesValid(wBytes, dBytes, vBytes))
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem bufs[3] { nullptr, nullptr, nullptr };
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { dst, *dBytes, &bufs[0] }, { q5kWeights, *wBytes, &bufs[1] }, { vec, *vBytes, &bufs[2] } });
        !ok)
        return ok;
    return dispatchWave32MatVec(m_lib.api(), m_queue, m_kMatVecQ5K, bufs, MatVecDims { rows, cols, m_matVecF16Wave32 });
}

std::expected<void, compute::ErrorCode> OpenCLBackend::matVecQ6K(compute::BufferId dst, compute::BufferId q6kWeights,
    compute::BufferId vec, std::size_t rows, std::size_t cols) noexcept
{
    if ((rows == 0) || (cols == 0) || ((cols % 256) != 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> wBytes = quantWeightBytes(rows, cols, 256, 210);
    const std::optional<std::size_t> dBytes = floatBytes(rows);
    const std::optional<std::size_t> vBytes = floatBytes(cols);
    if (!allSizesValid(wBytes, dBytes, vBytes))
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem bufs[3] { nullptr, nullptr, nullptr };
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { dst, *dBytes, &bufs[0] }, { q6kWeights, *wBytes, &bufs[1] }, { vec, *vBytes, &bufs[2] } });
        !ok)
        return ok;
    return dispatchWave32MatVec(m_lib.api(), m_queue, m_kMatVecQ6K, bufs, MatVecDims { rows, cols });
}

std::expected<void, compute::ErrorCode> OpenCLBackend::matVecIQ4XS(compute::BufferId dst,
    compute::BufferId iq4xsWeights, compute::BufferId vec, std::size_t rows, std::size_t cols) noexcept
{
    if ((rows == 0) || (cols == 0) || ((cols % 256) != 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> wBytes = quantWeightBytes(rows, cols, 256, 136);
    const std::optional<std::size_t> dBytes = floatBytes(rows);
    const std::optional<std::size_t> vBytes = floatBytes(cols);
    if (!allSizesValid(wBytes, dBytes, vBytes))
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem bufs[3] { nullptr, nullptr, nullptr };
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers(
            { { dst, *dBytes, &bufs[0] }, { iq4xsWeights, *wBytes, &bufs[1] }, { vec, *vBytes, &bufs[2] } });
        !ok)
        return ok;
    return dispatchWave32MatVec(m_lib.api(), m_queue, m_kMatVecIQ4XS, bufs, MatVecDims { rows, cols });
}

/// @details Check all byte extents before selecting a workgroup under `OCL-003-06` and OpenCL 1.2 §5.8.
std::expected<void, compute::ErrorCode> OpenCLBackend::matVecQ80(compute::BufferId dst, compute::BufferId q80Weights,
    compute::BufferId vec, std::size_t rows, std::size_t cols) noexcept
{
    if ((rows == 0) || (cols == 0) || ((cols % 32) != 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> wBytes = quantWeightBytes(rows, cols, 32, 34);
    const std::optional<std::size_t> dBytes = floatBytes(rows);
    const std::optional<std::size_t> vBytes = floatBytes(cols);
    if (!allSizesValid(wBytes, dBytes, vBytes))
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem dBuf = nullptr;
    ClMem wBuf = nullptr;
    ClMem vBuf = nullptr;
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { dst, *dBytes, &dBuf }, { q80Weights, *wBytes, &wBuf }, { vec, *vBytes, &vBuf } });
        !ok)
        return ok;
    const bool useSplitK = (m_kMatVecQ80SplitK != nullptr) && (rows <= 320) && (cols >= 2048);
    // OCL-003-23. Bind the kernel and its workgroup width to the same validated shape.
    const bool useTall = detail::useTallQ80(rows, cols, m_kTallQ80 != nullptr);
    const ClKernel k   = useSplitK
        ? m_kMatVecQ80SplitK
        : directQ80Kernel(m_kMatVecQ80, m_kOutputPair, m_kTallQ80, MatVecDims { rows, cols }, useTall);
    // OCL-003-24. Keep alternating kernel argument lists independent.
    detail::DecodeBindings::Projection& bindings = m_decodeBindings.quantised(useSplitK, useTall, k == m_kOutputPair);
    if (!bindings.bind(m_lib.api(), k, dBuf, wBuf, vBuf, static_cast<ClUInt>(rows), static_cast<ClUInt>(cols)))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    if (useSplitK)
        return launch1DWithLocal(k, rows * 128, 128);
    // OCL-003-06. Each 64-item group still owns two rows. Keep the measured shapes even and bounded.
    if (useTall)
        return launch1DWithLocal(k, rows * 32U, 64U);
    return launch1DWithLocal(k, q80Wave32GlobalSize(rows, cols, m_matVecQ80TwoRow), 32);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::matMatF32(const compute::MatMatParams& params) noexcept
{
    if ((params.rows == 0) || (params.cols == 0) || (params.batch == 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> dBytes = floatMatrixBytes(params.batch, params.rows);
    const std::optional<std::size_t> wBytes = floatMatrixBytes(params.rows, params.cols);
    const std::optional<std::size_t> mBytes = floatMatrixBytes(params.batch, params.cols);
    if (!dBytes || !wBytes || !mBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem bufs[3] { nullptr, nullptr, nullptr };
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.dst, *dBytes, &bufs[0] },
            { params.weights, *wBytes, &bufs[1] }, { params.mat, *mBytes, &bufs[2] } });
        !ok)
        return ok;
    if (!bindMatMatArgs(m_lib.api(), m_kMatMatF32, bufs, params))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return launch2DWithLocal(m_kMatMatF32, ((params.rows + 63) / 64) * 128, (params.batch + 31) / 32, 128, 1);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::matMatQ4K(const compute::MatMatParams& params) noexcept
{
    if ((params.rows == 0) || (params.cols == 0) || (params.batch == 0) || ((params.cols % 256) != 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> wBytes = quantWeightBytes(params.rows, params.cols, 256, 144);
    const std::optional<std::size_t> dBytes = floatMatrixBytes(params.batch, params.rows);
    const std::optional<std::size_t> mBytes = floatMatrixBytes(params.batch, params.cols);
    if (!wBytes || !dBytes || !mBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem bufs[3] { nullptr, nullptr, nullptr };
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.dst, *dBytes, &bufs[0] },
            { params.weights, *wBytes, &bufs[1] }, { params.mat, *mBytes, &bufs[2] } });
        !ok)
        return ok;
    const QuantMatMatKernels kernels { m_kMatMatSmallQ4K, m_kMatMatWmmaQ4K, m_kMatMatQ4K };
    return dispatchQuantMatMat(m_lib.api(), m_queue, kernels, bufs, params);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::matMatQ5K(const compute::MatMatParams& params) noexcept
{
    if ((params.rows == 0) || (params.cols == 0) || (params.batch == 0) || ((params.cols % 256) != 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> wBytes = quantWeightBytes(params.rows, params.cols, 256, 176);
    const std::optional<std::size_t> dBytes = floatMatrixBytes(params.batch, params.rows);
    const std::optional<std::size_t> mBytes = floatMatrixBytes(params.batch, params.cols);
    if (!wBytes || !dBytes || !mBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem bufs[3] { nullptr, nullptr, nullptr };
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.dst, *dBytes, &bufs[0] },
            { params.weights, *wBytes, &bufs[1] }, { params.mat, *mBytes, &bufs[2] } });
        !ok)
        return ok;
    const QuantMatMatKernels kernels { m_kMatMatSmallQ5K, m_kMatMatWmmaQ5K, m_kMatMatQ5K };
    return dispatchQuantMatMat(m_lib.api(), m_queue, kernels, bufs, params);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::matMatQ6K(const compute::MatMatParams& params) noexcept
{
    if ((params.rows == 0) || (params.cols == 0) || (params.batch == 0) || ((params.cols % 256) != 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> wBytes = quantWeightBytes(params.rows, params.cols, 256, 210);
    const std::optional<std::size_t> dBytes = floatMatrixBytes(params.batch, params.rows);
    const std::optional<std::size_t> mBytes = floatMatrixBytes(params.batch, params.cols);
    if (!wBytes || !dBytes || !mBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem bufs[3] { nullptr, nullptr, nullptr };
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.dst, *dBytes, &bufs[0] },
            { params.weights, *wBytes, &bufs[1] }, { params.mat, *mBytes, &bufs[2] } });
        !ok)
        return ok;
    const QuantMatMatKernels kernels { m_kMatMatSmallQ6K, m_kMatMatWmmaQ6K, m_kMatMatQ6K };
    return dispatchQuantMatMat(m_lib.api(), m_queue, kernels, bufs, params);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::matMatIQ4XS(const compute::MatMatParams& params) noexcept
{
    if ((params.rows == 0) || (params.cols == 0) || (params.batch == 0) || ((params.cols % 256) != 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> wBytes = quantWeightBytes(params.rows, params.cols, 256, 136);
    const std::optional<std::size_t> dBytes = floatMatrixBytes(params.batch, params.rows);
    const std::optional<std::size_t> mBytes = floatMatrixBytes(params.batch, params.cols);
    if (!wBytes || !dBytes || !mBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem bufs[3] { nullptr, nullptr, nullptr };
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.dst, *dBytes, &bufs[0] },
            { params.weights, *wBytes, &bufs[1] }, { params.mat, *mBytes, &bufs[2] } });
        !ok)
        return ok;
    const QuantMatMatKernels kernels { m_kMatMatSmallIQ4XS, m_kMatMatWmmaIQ4XS, m_kMatMatIQ4XS };
    return dispatchQuantMatMat(m_lib.api(), m_queue, kernels, bufs, params);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::matMatQ80(const compute::MatMatParams& params) noexcept
{
    if (!validMatMatShape(params, 32))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    if (params.batch == 1)
        return matVecQ80(params.dst, params.weights, params.mat, params.rows, params.cols);
    const std::optional<std::size_t> wBytes = quantWeightBytes(params.rows, params.cols, 32, 34);
    const std::optional<std::size_t> dBytes = floatMatrixBytes(params.batch, params.rows);
    const std::optional<std::size_t> mBytes = floatMatrixBytes(params.batch, params.cols);
    if (!wBytes || !dBytes || !mBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem bufs[3] { nullptr, nullptr, nullptr };
    if (const std::expected<void, compute::ErrorCode> ok = requireBuffers({ { params.dst, *dBytes, &bufs[0] },
            { params.weights, *wBytes, &bufs[1] }, { params.mat, *mBytes, &bufs[2] } });
        !ok)
        return ok;
    const QuantMatMatKernels kernels { m_kMatMatSmallQ80, m_kMatMatWmmaQ80, m_kMatMatQ80 };
    return dispatchQ80MatMat(m_lib.api(), m_queue, kernels, bufs, params);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::fusedSwiGluQ4K(const compute::FusedSwiGluParams& params) noexcept
{
    if ((params.rows == 0) || (params.cols == 0) || ((params.cols % 256) != 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> wBytes = quantWeightBytes(params.rows, params.cols, 256, 144);
    const std::optional<std::size_t> dBytes = floatBytes(params.rows);
    const std::optional<std::size_t> vBytes = floatBytes(params.cols);
    if (!allSizesValid(wBytes, dBytes, vBytes))
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem bufs[4] { nullptr, nullptr, nullptr, nullptr };
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.dst, *dBytes, &bufs[0] }, { params.gateWeights, *wBytes, &bufs[1] },
            { params.upWeights, *wBytes, &bufs[2] }, { params.vec, *vBytes, &bufs[3] } });
        !ok)
        return ok;
    return dispatchFusedSwiGlu(m_lib.api(), m_queue, m_kFusedSwiGluQ4K, bufs, params);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::fusedSwiGluQ5K(const compute::FusedSwiGluParams& params) noexcept
{
    if ((params.rows == 0) || (params.cols == 0) || ((params.cols % 256) != 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> wBytes = quantWeightBytes(params.rows, params.cols, 256, 176);
    const std::optional<std::size_t> dBytes = floatBytes(params.rows);
    const std::optional<std::size_t> vBytes = floatBytes(params.cols);
    if (!allSizesValid(wBytes, dBytes, vBytes))
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem bufs[4] { nullptr, nullptr, nullptr, nullptr };
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.dst, *dBytes, &bufs[0] }, { params.gateWeights, *wBytes, &bufs[1] },
            { params.upWeights, *wBytes, &bufs[2] }, { params.vec, *vBytes, &bufs[3] } });
        !ok)
        return ok;
    return dispatchFusedSwiGlu(m_lib.api(), m_queue, m_kFusedSwiGluQ5K, bufs, params);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::fusedSwiGluQ6K(const compute::FusedSwiGluParams& params) noexcept
{
    if ((params.rows == 0) || (params.cols == 0) || ((params.cols % 256) != 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> wBytes = quantWeightBytes(params.rows, params.cols, 256, 210);
    const std::optional<std::size_t> dBytes = floatBytes(params.rows);
    const std::optional<std::size_t> vBytes = floatBytes(params.cols);
    if (!allSizesValid(wBytes, dBytes, vBytes))
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem bufs[4] { nullptr, nullptr, nullptr, nullptr };
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.dst, *dBytes, &bufs[0] }, { params.gateWeights, *wBytes, &bufs[1] },
            { params.upWeights, *wBytes, &bufs[2] }, { params.vec, *vBytes, &bufs[3] } });
        !ok)
        return ok;
    return dispatchFusedSwiGlu(m_lib.api(), m_queue, m_kFusedSwiGluQ6K, bufs, params);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::fusedSwiGluQ80(const compute::FusedSwiGluParams& params) noexcept
{
    if ((params.rows == 0) || (params.cols == 0) || ((params.cols % 32) != 0))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    const std::optional<std::size_t> wBytes = quantWeightBytes(params.rows, params.cols, 32, 34);
    const std::optional<std::size_t> dBytes = floatBytes(params.rows);
    const std::optional<std::size_t> vBytes = floatBytes(params.cols);
    if (!allSizesValid(wBytes, dBytes, vBytes))
        return std::unexpected(compute::ErrorCode::InvalidSize);
    ClMem bufs[4] { nullptr, nullptr, nullptr, nullptr };
    if (const std::expected<void, compute::ErrorCode> ok
        = requireBuffers({ { params.dst, *dBytes, &bufs[0] }, { params.gateWeights, *wBytes, &bufs[1] },
            { params.upWeights, *wBytes, &bufs[2] }, { params.vec, *vBytes, &bufs[3] } });
        !ok)
        return ok;
    return dispatchFusedSwiGlu(m_lib.api(), m_queue, m_kFusedSwiGluQ80, bufs, params);
}

} // namespace opencl
