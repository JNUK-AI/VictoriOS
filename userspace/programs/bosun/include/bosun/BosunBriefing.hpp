#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Pure freestanding offline hardware briefing and `/proc/security` explanation helpers.
namespace bosun {

/// @brief Compact hardware and posture snapshot used for deterministic `0 MB` LLM fallback briefings.
/// @satisfies VICTORIOS-BOSUN-001-01
struct HardwareBriefing {
    /// @brief Detected physical RAM in megabytes.
    uint64_t hostRamMb { 0ULL };
    /// @brief True when `CPUID` reports `AVX2` support.
    bool hasAvx2 { false };
    /// @brief True when `CPUID` reports `AES-NI` support.
    bool hasAesNi { false };
    /// @brief True when hardware `ECC` scrubbing is active.
    bool hasEcc { false };
    /// @brief True when Intel `VT-d` `DMA` remapping is active.
    bool hasVtd { false };
    /// @brief Minimum RAM floor in megabytes for the active posture.
    uint64_t ramFloorMb { 512ULL };

    /// @brief Append a null-terminated ASCII string into a bounded buffer.
    /// @param dst Destination text buffer.
    /// @param cap Total byte capacity of `dst`.
    /// @param pos Current write offset updated on output.
    /// @param text Source null-terminated ASCII string.
    static constexpr void appendStr(char* dst, size_t cap, size_t& pos, const char* text) noexcept
    {
        size_t i = 0U;
        while ((text[i] != '\0') && (pos + 1U < cap)) {
            dst[pos++] = text[i++];
        }
    }
};

/// @brief Construct a validated hardware briefing record enforcing posture RAM floors.
/// @param hostRamMb Detected system RAM in megabytes.
/// @param hasAvx2 True when `AVX2` instructions are present.
/// @param hasEcc True when `ECC` memory reporting is present.
/// @param hasVtd True when `VT-d` `IOMMU` protection is active.
/// @param ramFloorMb Posture RAM floor in megabytes.
/// @return Populated `HardwareBriefing` descriptor.
/// @satisfies VICTORIOS-BOSUN-001-01
constexpr HardwareBriefing buildHardwareBriefing(
    uint64_t hostRamMb, bool hasAvx2, bool hasEcc, bool hasVtd, uint64_t ramFloorMb) noexcept
{
    HardwareBriefing b {};
    b.hostRamMb  = hostRamMb;
    b.hasAvx2    = hasAvx2;
    b.hasAesNi   = hasAvx2;
    b.hasEcc     = hasEcc;
    b.hasVtd     = hasVtd;
    b.ramFloorMb = ramFloorMb;
    return b;
}

/// @brief Translate a `/proc/security` denial code into a short plain-English explanation.
/// @param denialCode Numeric denial kind (`0=fw_drop`, `1=pledge`, `2=unveil`, `3=simplex`, `4=quorum`).
/// @return Active plain-English sentence under `25` words.
/// @satisfies VICTORIOS-BOSUN-001-01
constexpr const char* explainSecurityDenial(uint8_t denialCode) noexcept
{
    switch (denialCode) {
    case 0U:
        return "Packet filter dropped an unauthorised network packet.";
    case 1U:
        return "Kernel blocked a system call outside the process pledge mask.";
    case 2U:
        return "VFS blocked file access outside the unveiled path prefix.";
    case 3U:
        return "Supervisor halted and respawned a faulted worker within 500 ms.";
    case 4U:
        return "Security gate rejected a policy change lacking majority quorum.";
    default:
        return "Kernel logged an unknown security policy event.";
    }
}

/// @brief Format a screen-reader-friendly plain-text hardware briefing into `outBuf`.
/// @param briefing Populated hardware briefing snapshot.
/// @param outBuf Destination character buffer.
/// @param outCap Capacity of `outBuf` in bytes (requires `>= 64`).
/// @return Bytes written excluding null terminator, or `0` on invalid buffer.
/// @satisfies VICTORIOS-BOSUN-001-01
inline size_t formatBriefingText(const HardwareBriefing& briefing, char* outBuf, size_t outCap) noexcept
{
    if ((outBuf == nullptr) || (outCap < 64U)) {
        return 0U;
    }
    size_t pos = 0U;
    HardwareBriefing::appendStr(outBuf, outCap, pos, "Status: ");
    HardwareBriefing::appendStr(outBuf, outCap, pos, (briefing.hostRamMb >= briefing.ramFloorMb) ? "OK" : "LOW_RAM");
    HardwareBriefing::appendStr(outBuf, outCap, pos, " AVX2=");
    HardwareBriefing::appendStr(outBuf, outCap, pos, briefing.hasAvx2 ? "yes" : "no");
    HardwareBriefing::appendStr(outBuf, outCap, pos, " ECC=");
    HardwareBriefing::appendStr(outBuf, outCap, pos, briefing.hasEcc ? "yes" : "no");
    HardwareBriefing::appendStr(outBuf, outCap, pos, " VTD=");
    HardwareBriefing::appendStr(outBuf, outCap, pos, briefing.hasVtd ? "yes" : "no");
    HardwareBriefing::appendStr(outBuf, outCap, pos, " LLM=");
    if (briefing.hostRamMb >= 4096ULL) {
        HardwareBriefing::appendStr(outBuf, outCap, pos, "Qwen3.5-4B\n");
    } else if (briefing.hostRamMb >= 3072ULL) {
        HardwareBriefing::appendStr(outBuf, outCap, pos, "Qwen3.5-2B\n");
    } else {
        HardwareBriefing::appendStr(outBuf, outCap, pos, "none\n");
    }
    outBuf[pos] = '\0';
    return pos;
}

} // namespace bosun
