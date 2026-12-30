// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / OCL-001, OCL-002, OCL-003.
#pragma once

#include "opencl/OpenCLBackend.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>

namespace opencl::detail {

/// @brief Divide two unsigned sizes, rounding up without overflow.
/// @param[in] num Dividend value.
/// @param[in] den Non-zero divisor value.
/// @return Ceiling quotient of `num / den`.
/// @throws None (noexcept).
/// @satisfies OCL-003-27
[[nodiscard]] constexpr std::size_t ceilDiv(std::size_t num, std::size_t den) noexcept
{
    return (num / den) + (((num % den) != 0U) ? 1U : 0U);
}

/// @brief Describe complete pools and an optional single-key write.
/// @satisfies OCL-003-25
struct KeySubmission {
    std::size_t poolStart {}; ///< First pool that needs computation.
    std::size_t poolEnd {}; ///< Exclusive end of completed pools.
    std::optional<std::size_t> ringOffset {}; ///< Destination byte offset for a distinct single-key ring.
};

/// @brief Plan raw key storage and completed pools before validating buffer extents.
/// @details `OCL-003-25` uses the in-order queue for both the copy and fused paths.
/// @param[in] params Key shape, absolute position and buffer identities.
/// @return The submission range or no value for invalid dimensions.
/// @throws None (noexcept).
/// @satisfies OCL-003-25
[[nodiscard]] std::optional<KeySubmission> planKeySubmission(
    const compute::QsaAppendAndPoolKeysParams& params) noexcept;

/// @brief Choose the DeltaNet preparation workgroup size.
/// @details `OCL-003-27` retains the portable reduction for all other widths and profiles.
/// @param[in] width Elements per head.
/// @param[in] available True when the specialised kernel exists.
/// @return Work items per value head.
/// @throws None (noexcept).
/// @satisfies OCL-003-27
[[nodiscard]] inline std::size_t deltaPrepareLocalSize(std::size_t width, bool available) noexcept
{
    return ((width == 128U) && available) ? 32U : 64U;
}

/// @brief Check device indices before narrowing the kernel arguments.
/// @details `OCL-003-27` bounds both input ranges and the global work size for OpenCL 1.2.
/// @param[in] elements Convolution element count or no value on overflow.
/// @param[in] offset First alpha element.
/// @param[in] heads Number of value heads.
/// @return True when all indices and the largest launch fit.
/// @throws None (noexcept).
/// @satisfies OCL-003-27
[[nodiscard]] inline bool validDeltaPrepareExtent(
    std::optional<std::size_t> elements, std::size_t offset, std::size_t heads) noexcept
{
    constexpr std::size_t limit = std::numeric_limits<ClUInt>::max();
    return elements.has_value() && (*elements <= limit) && (offset <= limit) && (heads <= limit - offset)
        && (heads <= std::numeric_limits<std::size_t>::max() / 64U);
}

/// @brief Select the two-row output or vocabulary kernel after buffer validation.
/// @details `OCL-003-23` limits this path to complete row pairs on gfx1200 (OpenCL 1.2 section 5.8).
/// @param[in] rows Output rows on this device.
/// @param[in] cols Input column count.
/// @param[in] available Whether the profile supplies the paired kernel.
/// @return True for the output projection or either vocabulary partition.
/// @throws None (noexcept).
/// @satisfies OCL-003-23
[[nodiscard]] bool usePairedQ80(std::size_t rows, std::size_t cols, bool available) noexcept;

/// @brief Select the tall matrix path after buffer validation.
/// @details The same predicate controls kernel selection and the two-wave launch (OCL-003-23, OpenCL 1.2 section 5.8).
/// @param[in] rows Output row count.
/// @param[in] cols Input column count.
/// @param[in] available Whether the profile supplies the dedicated kernel.
/// @return True for a supported attention or recurrent matrix.
/// @throws None (noexcept).
/// @satisfies OCL-003-23
[[nodiscard]] bool useTallQ80(std::size_t rows, std::size_t cols, bool available) noexcept;

/// @brief Grows `buf` to hold at least `needBytes`, reallocating on growth.
/// @details `OCL-003-29` discards obsolete scores before growth. Queued commands retain their own references.
/// @param[in] api Resolved OpenCL API table.
/// @param[in] ctx Active OpenCL context.
/// @param[in,out] buf Existing scratch buffer handle.
/// @param[in,out] cap Existing capacity in bytes.
/// @param[in] needBytes Minimum required bytes.
/// @return `true` on success, or `false` on allocation failure.
/// @throws None (noexcept).
/// @satisfies OCL-003-29
[[nodiscard]] bool ensureQsaScratch(
    const ApiTable& api, ClContext ctx, ClMem& buf, std::size_t& cap, std::size_t needBytes) noexcept;

/// @brief Bound the sparse score allocation without shrinking a live buffer.
/// @details `OCL-003-28` limits geometric growth to the next power of two when representable.
/// @param[in] current Existing capacity in bytes.
/// @param[in] required Checked score matrix size in bytes.
/// @return Sufficient capacity without arithmetic wrap.
/// @throws None (noexcept).
/// @satisfies OCL-003-28
[[nodiscard]] std::size_t scoreCapacity(std::size_t current, std::size_t required) noexcept;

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
