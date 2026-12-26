#pragma once

#include <string_view>
#include <vector>

namespace opencl {

/// @brief Detects the best matching hardware kernel profile from OpenCL device metadata (`REQ-008`, `OCL-005`).
/// @details Matches `CL_DEVICE_VENDOR` and `CL_DEVICE_NAME` case-insensitively against known
///          `manufacturer/model` optimisation directories, falling back to `"generic"` otherwise.
/// @param[in] vendor OpenCL `CL_DEVICE_VENDOR` string.
/// @param[in] deviceName OpenCL `CL_DEVICE_NAME` string.
/// @return Profile identifier (`"amd/gfx1200"` or `"generic"`).
/// @throws None (noexcept).
[[nodiscard]] std::string_view detectHardwareProfile(std::string_view vendor, std::string_view deviceName) noexcept;

/// @brief Returns the ordered list of embedded OpenCL C 1.2 source units for `profile` (`REQ-008`, `REQ-009`,
/// `OCL-002`, `OCL-005`).
/// @details Always includes `generic/Common.cl`, `generic/Core.cl`, `generic/Quant.cl`, and
///          `generic/qwen/qwen35/Qwen35.cl`. Appends hardware-specific overrides (for example,
///          `amd/gfx1200/RDNA4.cl`) when `profile` matches.
/// @param[in] profile Profile identifier returned by `detectHardwareProfile` or `"generic"`.
/// @return Ordered vector of OpenCL C 1.2 program source views.
/// @throws std::bad_alloc when the returned vector fails to allocate.
[[nodiscard]] std::vector<std::string_view> kernelSourcesForProfile(std::string_view profile);

} // namespace opencl
