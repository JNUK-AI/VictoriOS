#pragma once

#include "gpu/amd/ellesmere/EllesmereTypes.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace gpu::amd::ellesmere {

/// @brief Minimum byte length required to hold an `ATOM` `VBIOS` header safely.
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-05
inline constexpr size_t kMinAtomBiosBytes = 0x80U;

/// @brief Parsed summary extracted safely from an `AMD` `ATOM` `VBIOS` `ROM` image.
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-05
struct AtomBiosSummary {
    /// @brief True when all `ROM` headers and table pointers pass bounds checks.
    bool valid { false };
    /// @brief Total `ROM` byte length supplied to the parser.
    size_t romBytes { 0U };
    /// @brief Offset of the master command table inside `ROM`.
    uint16_t cmdTableOffset { 0U };
    /// @brief Offset of the master data table inside `ROM`.
    uint16_t dataTableOffset { 0U };
    /// @brief Firmware revision tag decoded from the `ATOM` header.
    uint32_t firmwareSignature { 0U };
};

/// @brief Read one little-endian 16-bit word from a bounds-checked `ROM` span.
/// @param rom Source `ROM` bytes.
/// @param offset Byte offset strictly below `rom.size() - 1`.
/// @return Decoded 16-bit value.
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-05
inline uint16_t readRomLe16(victorios::types::Span<const uint8_t> rom, size_t offset) noexcept
{
    const uint32_t lo = static_cast<uint32_t>(rom[offset]);
    const uint32_t hi = static_cast<uint32_t>(rom[offset + 1U]) << 8U;
    return static_cast<uint16_t>(lo | hi);
}

/// @brief Check whether `hdrOff` points at the four-byte `ATOM` signature.
/// @param rom Source `ROM` bytes with at least `hdrOff + 8` bytes available.
/// @param hdrOff Validated header start offset.
/// @return True when `ATOM` magic matches.
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-05
inline bool hasAtomSignature(victorios::types::Span<const uint8_t> rom, size_t hdrOff) noexcept
{
    return (rom[hdrOff + 4U] == 'A') && (rom[hdrOff + 5U] == 'T') && (rom[hdrOff + 6U] == 'O')
        && (rom[hdrOff + 7U] == 'M');
}

/// @brief Parse an untrusted `AMD` `ATOM` `VBIOS` `ROM` image without out-of-bounds reads.
/// @param rom Untrusted `ROM` byte span.
/// @param outSummary Receives decoded header offsets when valid.
/// @return True when `PCI` `ROM`, `ATOM` magic, and master table pointers validate.
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-05
inline bool parseAtomBiosRom(victorios::types::Span<const uint8_t> rom, AtomBiosSummary& outSummary) noexcept
{
    outSummary.valid             = false;
    outSummary.romBytes          = 0U;
    outSummary.cmdTableOffset    = 0U;
    outSummary.dataTableOffset   = 0U;
    outSummary.firmwareSignature = 0U;
    if ((rom.data() == nullptr) || (rom.size() < kMinAtomBiosBytes) || (rom[0] != 0x55U) || (rom[1] != 0xAAU))
        return false;
    const size_t hdrOff = static_cast<size_t>(readRomLe16(rom, 0x48U));
    if ((hdrOff < 0x20U) || (hdrOff > rom.size()) || (rom.size() - hdrOff < 0x24U) || !hasAtomSignature(rom, hdrOff))
        return false;
    const uint16_t cmdOff  = readRomLe16(rom, hdrOff + 0x1EU);
    const uint16_t dataOff = readRomLe16(rom, hdrOff + 0x20U);
    if ((static_cast<size_t>(cmdOff) >= rom.size()) || (static_cast<size_t>(dataOff) >= rom.size()))
        return false;
    outSummary.valid             = true;
    outSummary.romBytes          = rom.size();
    outSummary.cmdTableOffset    = cmdOff;
    outSummary.dataTableOffset   = dataOff;
    outSummary.firmwareSignature = static_cast<uint32_t>(rom[hdrOff + 8U])
        | (static_cast<uint32_t>(rom[hdrOff + 9U]) << 8U) | (static_cast<uint32_t>(rom[hdrOff + 10U]) << 16U)
        | (static_cast<uint32_t>(rom[hdrOff + 11U]) << 24U);
    return true;
}

/// @brief Validated `UEFI` `GOP` scanout reservation preserved inside `BAR0` `VRAM`.
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-06
struct GopScanoutInfo {
    /// @brief True when a live scanout reservation is active.
    bool active { false };
    /// @brief Byte offset of the active scanout surface inside `VRAM`.
    uint64_t vramOffset { 0ULL };
    /// @brief Visible scanout width in pixels.
    uint32_t width { 0U };
    /// @brief Visible scanout height in pixels.
    uint32_t height { 0U };
    /// @brief Stride of one scan line in 32-bit pixels.
    uint32_t pitchPixels { 0U };
    /// @brief Total byte size reserved for the scanout surface.
    uint64_t byteLength { 0ULL };
};

/// @brief Validate that a `GOP` scanout buffer fits cleanly inside `vramApertureBytes`.
/// @param request Candidate `GOP` offset and dimensions.
/// @param vramApertureBytes Total mapped `VRAM` aperture size.
/// @param outInfo Receives the validated reservation descriptor.
/// @return True when dimensions are non-zero and fit without overflow.
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-06
inline bool validateGopScanout(
    const GopScanoutInfo& request, uint64_t vramApertureBytes, GopScanoutInfo& outInfo) noexcept
{
    outInfo.active      = false;
    outInfo.vramOffset  = 0ULL;
    outInfo.width       = 0U;
    outInfo.height      = 0U;
    outInfo.pitchPixels = 0U;
    outInfo.byteLength  = 0ULL;
    if ((request.width == 0U) || (request.height == 0U) || (request.pitchPixels < request.width)
        || (vramApertureBytes == 0ULL)) {
        return false;
    }
    const uint64_t bytes = static_cast<uint64_t>(request.pitchPixels) * static_cast<uint64_t>(request.height) * 4ULL;
    if ((bytes == 0ULL) || (request.vramOffset >= vramApertureBytes)
        || (bytes > (vramApertureBytes - request.vramOffset))) {
        return false;
    }
    outInfo.active      = true;
    outInfo.vramOffset  = request.vramOffset;
    outInfo.width       = request.width;
    outInfo.height      = request.height;
    outInfo.pitchPixels = request.pitchPixels;
    outInfo.byteLength  = bytes;
    return true;
}

} // namespace gpu::amd::ellesmere
