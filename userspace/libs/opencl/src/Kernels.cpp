// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / OCL-002, OCL-005.
#include "opencl/Kernels.hpp"

#include <cctype>

#if __has_include("EmbeddedKernels.hpp")
#include "EmbeddedKernels.hpp"
#else
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace opencl::detail {

/// @brief Load one OpenCL C source file relative to `Kernels.cpp` for standalone sanitiser builds.
/// @param[in] relPath Relative path from `userspace/libs/opencl/`.
/// @return File contents stored inside a static string buffer.
/// @satisfies OCL-002-02
inline const std::string& loadKernelSourceFallback(const char* relPath)
{
    const std::filesystem::path base = std::filesystem::path(__FILE__).parent_path().parent_path();
    std::ifstream in(base / relPath, std::ios::binary);
    static thread_local std::string scratch;
    scratch.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return scratch;
}

/// @brief Fallback embedded source wrapper for `generic/Common.cl`.
/// @return Persistent source view.
/// @satisfies OCL-002-02
inline std::string_view fallbackGenericCommonSource()
{
    static const std::string data = loadKernelSourceFallback("kernels/generic/Common.cl");
    return data;
}

/// @brief Fallback embedded source wrapper for `generic/Core.cl`.
/// @return Persistent source view.
/// @satisfies OCL-002-02
inline std::string_view fallbackGenericCoreSource()
{
    static const std::string data = loadKernelSourceFallback("kernels/generic/Core.cl");
    return data;
}

/// @brief Fallback embedded source wrapper for `generic/Quant.cl`.
/// @return Persistent source view.
/// @satisfies OCL-002-02
inline std::string_view fallbackGenericQuantSource()
{
    static const std::string data = loadKernelSourceFallback("kernels/generic/Quant.cl");
    return data;
}

/// @brief Fallback embedded source wrapper for `generic/qwen/qwen35/Qwen35.cl`.
/// @return Persistent source view.
/// @satisfies OCL-002-02
inline std::string_view fallbackGenericQwen35Source()
{
    static const std::string data = loadKernelSourceFallback("kernels/generic/qwen/qwen35/Qwen35.cl");
    return data;
}

/// @brief Fallback embedded source wrapper for `amd/gfx1200/RDNA4.cl`.
/// @return Persistent source view.
/// @satisfies OCL-002-02
inline std::string_view fallbackAmdGfx1200Source()
{
    static const std::string data = loadKernelSourceFallback("kernels/amd/gfx1200/RDNA4.cl");
    return data;
}

} // namespace opencl::detail
#endif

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
#if __has_include("EmbeddedKernels.hpp")
    sources.emplace_back(detail::genericCommonSource);
    sources.emplace_back(detail::genericCoreSource);
    sources.emplace_back(detail::genericQuantSource);
    sources.emplace_back(detail::genericQwen35Source);
    if (profile == "amd/gfx1200")
        sources.emplace_back(detail::amdGfx1200Source);
#else
    sources.emplace_back(detail::fallbackGenericCommonSource());
    sources.emplace_back(detail::fallbackGenericCoreSource());
    sources.emplace_back(detail::fallbackGenericQuantSource());
    sources.emplace_back(detail::fallbackGenericQwen35Source());
    if (profile == "amd/gfx1200")
        sources.emplace_back(detail::fallbackAmdGfx1200Source());
#endif
    return sources;
}

} // namespace opencl
