#include <stddef.h>
#include <stdint.h>

/// @brief Compact diagnostics console overlay displaying live posture, `EDAC`, redundancy, and security summaries.
namespace victorios::drv {

namespace {

/// @brief Append a null-terminated string into a bounded console overlay buffer.
/// @param dst Destination line buffer.
/// @param cap Total byte capacity of `dst`.
/// @param pos Current write offset updated on output.
/// @param text Source null-terminated string.
/// @satisfies VICTORIOS-BOSUN-001-03
void appendOverlayText(char* dst, size_t cap, size_t& pos, const char* text) noexcept
{
    size_t i = 0U;
    while ((text[i] != '\0') && (pos + 1U < cap)) {
        dst[pos++] = text[i++];
    }
}

} // namespace

/// @brief Format a single plain-text, screen-reader-friendly Bosun status overlay line.
/// @param postureName Active posture identifier string.
/// @param edacCorrected Count of corrected `EDAC` events.
/// @param secDenials Count of `/proc/security` denial events.
/// @param outBuf Destination character buffer.
/// @param outCap Capacity of `outBuf` in bytes (requires `>= 32`).
/// @return Bytes written excluding trailing null byte, or `0` on invalid buffer.
/// @satisfies VICTORIOS-BOSUN-001-03
size_t renderBosunOverlayLine(
    const char* postureName, uint32_t edacCorrected, uint32_t secDenials, char* outBuf, size_t outCap) noexcept
{
    if ((postureName == nullptr) || (outBuf == nullptr) || (outCap < 32U)) {
        return 0U;
    }
    size_t pos = 0U;
    appendOverlayText(outBuf, outCap, pos, "BOSUN posture=");
    appendOverlayText(outBuf, outCap, pos, postureName);
    appendOverlayText(outBuf, outCap, pos, (edacCorrected == 0U) ? " edac=ok" : " edac=ce");
    appendOverlayText(outBuf, outCap, pos, (secDenials == 0U) ? " sec=clean\n" : " sec=deny\n");
    outBuf[pos] = '\0';
    return pos;
}

/// @brief Refresh the cached Bosun overlay line without modifying `DriverMain.cpp` line budget.
/// @param postureName Active deployment posture label.
/// @param edacCorrected Corrected `EDAC` counter.
/// @param secDenials Security denial counter.
/// @return True when overlay line refreshed cleanly.
/// @satisfies VICTORIOS-BOSUN-001-03
bool refreshBosunOverlay(const char* postureName, uint32_t edacCorrected, uint32_t secDenials) noexcept
{
    static char cachedLine[128] {};
    return renderBosunOverlayLine(postureName, edacCorrected, secDenials, cachedLine, sizeof(cachedLine)) > 0U;
}

} // namespace victorios::drv
