// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / OCL-001, OCL-002, OCL-003.
#pragma once

#include "opencl/OpenCLBackend.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>

namespace opencl::detail {

/// @brief Select the tall matrix path after buffer validation.
/// @details The same predicate controls kernel selection and the two-wave launch (OCL-003-23, OpenCL 1.2 section 5.8).
/// @param[in] rows Output row count.
/// @param[in] cols Input column count.
/// @param[in] available Whether the profile supplies the dedicated kernel.
/// @return True for a supported attention or recurrent matrix.
/// @throws None (noexcept).
/// @satisfies OCL-003-23
[[nodiscard]] bool useTallQ80(std::size_t rows, std::size_t cols, bool available) noexcept;

/// @brief Choose the workgroup size for sparse Split-K decode.
/// @details Group eight query heads that share a cache head on the profiled `Q4_0` shape (`OCL-003-16`).
/// @param[in] params Validated sparse attention dimensions and storage format.
/// @return Number of Wave32 groups per workgroup.
/// @throws None (noexcept).
/// @satisfies OCL-003-16
[[nodiscard]] std::size_t sparseLocalWaves(const compute::GqaAttentionSparseParams& params) noexcept;

/// @brief Describes one required OpenCL buffer binding for batch validation.
/// @satisfies OCL-003-22
struct BufferSpec {
    compute::BufferId id { compute::invalidBufferId }; ///< Buffer identifier to resolve.
    std::size_t requiredBytes { 0 }; ///< Minimum required size in bytes.
    ClMem* out { nullptr }; ///< Destination handle pointer.
};

/// @brief Performs overflow-checked multiplication of two `std::size_t` values.
/// @param[in] lhs First factor.
/// @param[in] rhs Second factor.
/// @return Product on success, or `std::nullopt` on overflow.
/// @throws None (noexcept).
/// @satisfies OCL-003-02
[[nodiscard]] inline std::optional<std::size_t> checkedMul(std::size_t lhs, std::size_t rhs) noexcept
{
    if ((lhs != 0) && (rhs > std::numeric_limits<std::size_t>::max() / lhs))
        return std::nullopt;
    return lhs * rhs;
}

/// @brief Computes overflow-checked byte count for `count` floats.
/// @param[in] count Float element count.
/// @return Byte count, or `std::nullopt` on overflow.
/// @throws None (noexcept).
/// @satisfies OCL-003-21
[[nodiscard]] inline std::optional<std::size_t> floatBytes(std::size_t count) noexcept
{
    return checkedMul(count, sizeof(float));
}

/// @brief Sets a single typed OpenCL kernel argument.
/// @tparam T Argument type (buffer handle or scalar).
/// @param[in] api Resolved OpenCL API table.
/// @param[in] kernel Target kernel handle.
/// @param[in] index Zero-based argument index.
/// @param[in] value Value passed to `clSetKernelArg`.
/// @return `true` when `clSetKernelArg` returns `CL_SUCCESS`.
/// @throws None (noexcept).
/// @satisfies OCL-003-22
template <typename T>
[[nodiscard]] inline bool setArg(const ApiTable& api, ClKernel kernel, ClUInt index, const T& value) noexcept
{
    return api.setKernelArg(kernel, index, sizeof(T), &value) == clSuccess;
}

/// @brief Sets consecutive kernel arguments starting at `baseIndex`.
/// @tparam Args Argument value types.
/// @param[in] api Resolved OpenCL API table.
/// @param[in] kernel Target kernel handle.
/// @param[in] baseIndex Starting zero-based argument index.
/// @param[in] args Argument values in parameter order.
/// @return `true` when every `clSetKernelArg` call returns `CL_SUCCESS`.
/// @throws None (noexcept).
/// @satisfies OCL-003-22
template <typename... Args>
[[nodiscard]] inline bool setArgs(const ApiTable& api, ClKernel kernel, ClUInt baseIndex, const Args&... args) noexcept
{
    ClUInt idx = baseIndex;
    return (setArg(api, kernel, idx++, args) && ...);
}

} // namespace opencl::detail
