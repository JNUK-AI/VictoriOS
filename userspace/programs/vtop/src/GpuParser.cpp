#include "vtop/TelemetryParsers.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <sstream>

namespace vtop {

namespace {

#if defined(_LIBCPP_VERSION)
/// @brief Check whether `sv` begins as a strict decimal number without hex prefixes.
/// @param sv Source view.
/// @return True when eligible for strict `strtod` parsing.
/// @satisfies VTOP-003-03
bool isStrictGpuDecimalPrefix(std::string_view sv) noexcept
{
    if (sv.empty() || (sv.size() >= 128U))
        return false;
    const unsigned char first = static_cast<unsigned char>(sv[0]);
    if (((first < '0') || (first > '9')) && (first != '-'))
        return false;
    return !((sv.size() >= 2U) && (sv[0] == '0') && ((sv[1] == 'x') || (sv[1] == 'X')));
}
#endif

/// @brief Parse one finite double field.
/// @param sv Source view.
/// @param out Destination double.
/// @return True when parsed cleanly.
/// @satisfies VTOP-003-03
bool parseGpuDouble(std::string_view sv, double& out) noexcept
{
    if (sv.empty())
        return false;
#if defined(_LIBCPP_VERSION)
    if (!isStrictGpuDecimalPrefix(sv))
        return false;
    char buf[128] {};
    std::memcpy(buf, sv.data(), sv.size());
    char* ptr        = nullptr;
    const double val = std::strtod(buf, &ptr);
    if ((ptr != (buf + sv.size())) || !std::isfinite(val))
        return false;
    out = val;
    return true;
#else
    double val           = 0.0;
    const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), val);
    if ((ec != std::errc {}) || (ptr != (sv.data() + sv.size())) || !std::isfinite(val))
        return false;
    out = val;
    return true;
#endif
}

/// @brief Table-driven binding for `uint64_t` GPU telemetry keys.
/// @satisfies VTOP-003-03
struct GpuU64Binding final {
    /// @brief Key identifier.
    std::string_view key;
    /// @brief Destination member pointer on `GpuRawSample`.
    std::uint64_t GpuRawSample::* member;
};

/// @brief Apply one unsigned 64-bit GPU metric key (`mem_*`, `power_mw`, `clock_mhz`).
/// @param key Key identifier.
/// @param val Value text.
/// @param sample Destination sample.
/// @return True when matched and valid.
/// @satisfies VTOP-003-03
bool applyGpuU64Token(std::string_view key, std::string_view val, GpuRawSample& sample) noexcept
{
    static constexpr std::array<GpuU64Binding, 4U> kBindings
        = { { { "mem_used_kb", &GpuRawSample::memUsedKb }, { "mem_total_kb", &GpuRawSample::memTotalKb },
            { "power_mw", &GpuRawSample::powerMw }, { "clock_mhz", &GpuRawSample::clockMhz } } };
    for (const GpuU64Binding& b : kBindings) {
        if (b.key == key) {
            std::uint64_t u64 = 0ULL;
            if (!parseBoundedUint64(val, u64))
                return false;
            sample.*(b.member) = u64;
            return true;
        }
    }
    return false;
}

/// @brief Apply one `key=value` token from a `/proc/gpu` record into `sample`.
/// @param key Key identifier.
/// @param val Value text.
/// @param sample Destination GPU sample.
/// @return True when recognised and valid.
/// @satisfies VTOP-003-03
bool applyGpuToken(std::string_view key, std::string_view val, GpuRawSample& sample)
{
    if (key == "name") {
        sample.name = sanitiseCmdline(val.substr(0U, 48U));
        return true;
    }
    if (key == "id") {
        std::uint64_t u64 = 0ULL;
        if (!parseBoundedUint64(val, u64) || (u64 > std::numeric_limits<std::uint32_t>::max()))
            return false;
        sample.id = static_cast<std::uint32_t>(u64);
        return true;
    }
    if ((key == "util_pct") || (key == "temp_c")) {
        double dbl = 0.0;
        if (!parseGpuDouble(val, dbl))
            return false;
        if (key == "util_pct")
            sample.utilPercent = dbl;
        else
            sample.tempC = dbl;
        return true;
    }
    return applyGpuU64Token(key, val, sample);
}

/// @brief Parse one space-separated `key=value` `/proc/gpu` record line.
/// @param line Single text line.
/// @param sample Destination GPU sample.
/// @return True when at least two fields parsed cleanly.
/// @satisfies VTOP-003-03
bool parseGpuLine(std::string_view line, GpuRawSample& sample)
{
    std::istringstream iss { std::string(line) };
    std::string token {};
    std::size_t matched = 0U;
    while (iss >> token) {
        if (token.starts_with("#"))
            break;
        const std::size_t eq = token.find('=');
        if (eq == std::string::npos)
            return false;
        const std::string_view key(token.data(), eq);
        const std::string_view val(token.data() + eq + 1U, token.size() - eq - 1U);
        if (applyGpuToken(key, val, sample))
            ++matched;
    }
    if (sample.name.empty())
        sample.name = "gpu" + std::to_string(sample.id);
    return matched >= 2U;
}

} // namespace

/// @brief Parse vendor-neutral graphics telemetry records.
bool parseProcGpu(std::string_view content, std::vector<GpuRawSample>& out)
{
    out.clear();
    std::size_t pos = 0U;
    while ((pos < content.size()) && (out.size() < kMaxGpus)) {
        const std::size_t nl        = content.find('\n', pos);
        const std::size_t end       = nl == std::string_view::npos ? content.size() : nl;
        const std::string_view line = content.substr(pos, end - pos);
        pos                         = nl == std::string_view::npos ? content.size() : (nl + 1U);

        if (line.empty() || line.starts_with("#"))
            continue;
        GpuRawSample sample {};
        if (parseGpuLine(line, sample))
            out.push_back(std::move(sample));
    }
    return !out.empty();
}

} // namespace vtop
