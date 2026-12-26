// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / OCL-002, OCL-005.
#include "opencl/Kernels.hpp"

#include "EmbeddedKernels.hpp"

#include <cctype>

namespace opencl {

namespace {

/// @brief Case-insensitive substring check without heap allocation.
/// @param[in] haystack String to search within.
/// @param[in] needle Lowercase substring to locate.
/// @return `true` when `needle` appears anywhere in `haystack` ignoring ASCII case.
/// @throws None (noexcept).
/// @satisfies OCL-002-02
[[nodiscard]] bool containsInsensitive(std::string_view haystack, std::string_view needle) noexcept
{
    if (needle.empty() || (haystack.size() < needle.size()))
        return false;
    for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool match = true;
        for (std::size_t j = 0; j < needle.size(); ++j) {
            const auto a = static_cast<unsigned char>(haystack[i + j]);
            const auto b = static_cast<unsigned char>(needle[j]);
            if (std::tolower(a) != std::tolower(b)) {
                match = false;
                break;
            }
        }
        if (match)
            return true;
    }
    return false;
}

} // namespace

/// @satisfies OCL-002-02
std::string_view detectHardwareProfile(std::string_view vendor, std::string_view deviceName) noexcept
{
    const bool isAmd
        = vendor.empty() || containsInsensitive(vendor, "amd") || containsInsensitive(vendor, "advanced micro devices");
    if (isAmd && containsInsensitive(deviceName, "gfx1200"))
        return "amd/gfx1200";
    return "generic";
}

/// @satisfies OCL-002-02
std::vector<std::string_view> kernelSourcesForProfile(std::string_view profile)
{
    std::vector<std::string_view> sources;
    sources.reserve(5);
    sources.emplace_back(detail::genericCommonSource);
    sources.emplace_back(detail::genericCoreSource);
    sources.emplace_back(detail::genericQuantSource);
    sources.emplace_back(detail::genericQwen35Source);
    if (profile == "amd/gfx1200")
        sources.emplace_back(detail::amdGfx1200Source);
    return sources;
}

} // namespace opencl
