#include "vtop/TelemetryParsers.hpp"

namespace vtop {

namespace {

/// @brief Trim surrounding ASCII whitespace from `sv`.
/// @param sv Source view.
/// @return Trimmed slice.
/// @satisfies VTOP-002-02
std::string_view trimSlice(std::string_view sv) noexcept
{
    while (!sv.empty() && ((sv.front() == ' ') || (sv.front() == '\t') || (sv.front() == '\r') || (sv.front() == '\n')))
        sv.remove_prefix(1U);
    while (!sv.empty() && ((sv.back() == ' ') || (sv.back() == '\t') || (sv.back() == '\r') || (sv.back() == '\n')))
        sv.remove_suffix(1U);
    return sv;
}

/// @brief Assign one hardware/ECAM/IMC `/proc/ras` field into `out`.
/// @param key Field key.
/// @param num Parsed numeric value.
/// @param out Destination RAS snapshot.
/// @return True when key matched.
/// @satisfies VTOP-002-02
bool applyRasHardwareField(std::string_view key, std::uint64_t num, RasSnapshot& out) noexcept
{
    if (key == "EcamBus0")
        out.ecamBus0 = num;
    else if (key == "EcamUncore")
        out.ecamUncore = num;
    else if (key == "IioRasBound")
        out.iioRasBound = num;
    else if (key == "PcuRasBound")
        out.pcuRasBound = num;
    else if (key == "ImcChannels")
        out.imcChannels = num;
    else if (key == "IioSeverity")
        out.iioSeverity = num;
    else if (key == "ImcCorrErrors")
        out.imcCorrErrors = num;
    else if (key == "ImcMaxTempC")
        out.imcMaxTempC = num;
    else
        return false;
    return true;
}

/// @brief Assign one device/IRQ/failover `/proc/ras` field into `out`.
/// @param key Field key.
/// @param val Raw value text.
/// @param out Destination RAS snapshot.
/// @return True when key matched and parsed.
/// @satisfies VTOP-002-02
bool applyRasPlatformField(std::string_view key, std::string_view val, RasSnapshot& out) noexcept
{
    std::uint64_t num = 0ULL;
    if ((key == "PlatformMsiMask") || (key == "IrqSlotMask")) {
        if (!parseHexUint64(val, num))
            return false;
        if (key == "PlatformMsiMask")
            out.platformMsiMask = num;
        else
            out.irqSlotMask = num;
        return true;
    }
    if (!parseBoundedUint64(val, num))
        return false;
    if (applyRasHardwareField(key, num, out))
        return true;
    if (key == "EhciCount")
        out.ehciCount = num;
    else if (key == "GpuCount")
        out.gpuCount = num;
    else if (key == "PlatformIrqCount")
        out.platformIrqCount = num;
    else if (key == "UsbHidEvents")
        out.usbHidEvents = num;
    else if (key == "PlatformFailovers")
        out.platformFailovers = num;
    else
        return false;
    return true;
}

} // namespace

/// @brief Parse platform reliability counter records.
bool parseProcRas(std::string_view content, RasSnapshot& out)
{
    out             = RasSnapshot {};
    bool matched    = false;
    std::size_t pos = 0U;
    while (pos < content.size()) {
        const std::size_t nl        = content.find('\n', pos);
        const std::size_t end       = nl == std::string_view::npos ? content.size() : nl;
        const std::string_view line = trimSlice(content.substr(pos, end - pos));
        pos                         = nl == std::string_view::npos ? content.size() : (nl + 1U);

        const std::size_t colon = line.find(':');
        if (colon == std::string_view::npos)
            continue;
        if (applyRasPlatformField(trimSlice(line.substr(0U, colon)), trimSlice(line.substr(colon + 1U)), out))
            matched = true;
    }
    return matched;
}

} // namespace vtop
