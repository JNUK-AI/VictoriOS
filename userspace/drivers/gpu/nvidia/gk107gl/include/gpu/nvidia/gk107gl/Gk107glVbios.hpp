#pragma once

#include "gpu/nvidia/gk107gl/Gk107glTypes.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace gpu::nvidia::gk107gl {

/// @brief Minimum byte length required to hold an `NVIDIA` `BIT` `VBIOS` header safely.
/// @satisfies VICTORIOS-DRV-GK107GL-001-05
inline constexpr size_t kMinNvidiaVbiosBytes = 0x40U;

/// @brief Maximum byte prefix scanned when searching for the `BIT` signature.
/// @satisfies VICTORIOS-DRV-GK107GL-001-05
inline constexpr size_t kMaxVbiosScanBytes = 0x4000U;

/// @brief Parsed summary extracted safely from an `NVIDIA` `BIT` `VBIOS` `ROM` image.
/// @satisfies VICTORIOS-DRV-GK107GL-001-05
struct NvidiaVbiosSummary {
    /// @brief True when all `ROM` headers, checksums, and token pointers pass bounds checks.
    bool valid { false };
    /// @brief Total `ROM` byte length supplied to the parser.
    size_t romBytes { 0U };
    /// @brief Offset of the `BIT` header inside `ROM`.
    uint16_t bitHeaderOffset { 0U };
    /// @brief Byte offset of the `DCB` table decoded from token `'D'`.
    uint16_t dcbTableOffset { 0U };
    /// @brief Firmware version word decoded from token `'B'`.
    uint32_t biosVersion { 0U };
    /// @brief Number of parsed `BIT` token descriptors.
    uint8_t tokenCount { 0U };
};

/// @brief Read one little-endian 16-bit word from a bounds-checked `ROM` span.
/// @param rom Source `ROM` bytes.
/// @param offset Byte offset strictly below `rom.size() - 1`.
/// @return Decoded 16-bit value.
/// @satisfies VICTORIOS-DRV-GK107GL-001-05
inline uint16_t readRomLe16(victorios::types::Span<const uint8_t> rom, size_t offset) noexcept
{
    const uint32_t lo = static_cast<uint32_t>(rom[offset]);
    const uint32_t hi = static_cast<uint32_t>(rom[offset + 1U]) << 8U;
    return static_cast<uint16_t>(lo | hi);
}

/// @brief Read one little-endian 32-bit dword from a bounds-checked `ROM` span.
/// @param rom Source `ROM` bytes.
/// @param offset Byte offset strictly below `rom.size() - 3`.
/// @return Decoded 32-bit value.
/// @satisfies VICTORIOS-DRV-GK107GL-001-05
inline uint32_t readRomLe32(victorios::types::Span<const uint8_t> rom, size_t offset) noexcept
{
    return static_cast<uint32_t>(rom[offset]) | (static_cast<uint32_t>(rom[offset + 1U]) << 8U)
        | (static_cast<uint32_t>(rom[offset + 2U]) << 16U) | (static_cast<uint32_t>(rom[offset + 3U]) << 24U);
}

/// @brief Check whether `offset` holds the six-byte `BIT` header signature.
/// @param rom Source `ROM` bytes with at least `offset + 6` bytes available.
/// @param offset Candidate header byte offset.
/// @return True when `{0xFF, 0xB8, 'B', 'I', 'T', 0x00}` matches.
/// @satisfies VICTORIOS-DRV-GK107GL-001-05
inline bool hasBitSignature(victorios::types::Span<const uint8_t> rom, size_t offset) noexcept
{
    return (rom[offset] == 0xFFU) && (rom[offset + 1U] == 0xB8U) && (rom[offset + 2U] == 'B')
        && (rom[offset + 3U] == 'I') && (rom[offset + 4U] == 'T') && (rom[offset + 5U] == 0x00U);
}

/// @brief Locate the `BIT` header offset inside a bounded `VBIOS` prefix.
/// @param rom Source `ROM` byte span.
/// @param outOffset Receives the located byte offset.
/// @return True when a valid `BIT` signature is found.
/// @satisfies VICTORIOS-DRV-GK107GL-001-05
inline bool findBitHeader(victorios::types::Span<const uint8_t> rom, size_t& outOffset) noexcept
{
    outOffset          = 0U;
    const size_t limit = (rom.size() < kMaxVbiosScanBytes) ? rom.size() : kMaxVbiosScanBytes;
    if (limit < 12U)
        return false;
    const size_t maxStart = limit - 12U;
    for (size_t off = 2U; off <= maxStart; ++off) {
        if (hasBitSignature(rom, off)) {
            outOffset = off;
            return true;
        }
    }
    return false;
}

/// @brief Verify the 8-bit additive checksum of a `BIT` header slice.
/// @param rom Source `ROM` byte span.
/// @param hdrOff Validated start offset of the `BIT` header.
/// @param hdrLen Declared header length in bytes.
/// @return True when the slice fits inside `rom` and sums to zero modulo `256`.
/// @satisfies VICTORIOS-DRV-GK107GL-001-05
inline bool verifyBitHeaderChecksum(victorios::types::Span<const uint8_t> rom, size_t hdrOff, size_t hdrLen) noexcept
{
    if ((hdrLen < 12U) || (hdrLen > 32U) || (hdrOff > rom.size()) || (hdrLen > (rom.size() - hdrOff)))
        return false;
    uint32_t sum = 0U;
    for (size_t i = 0U; i < hdrLen; ++i)
        sum += static_cast<uint32_t>(rom[hdrOff + i]);
    return (sum & 0xFFU) == 0U;
}

/// @brief Decode one validated `BIT` token descriptor into `outSummary`.
/// @param rom Source `ROM` byte span.
/// @param entryOff Validated byte offset of the token descriptor.
/// @param outSummary Destination summary updated with token fields.
/// @return True when token data and referenced table offsets fit inside `rom`.
/// @satisfies VICTORIOS-DRV-GK107GL-001-07
inline bool applyBitToken(
    victorios::types::Span<const uint8_t> rom, size_t entryOff, NvidiaVbiosSummary& outSummary) noexcept
{
    const uint8_t id     = rom[entryOff];
    const size_t dataLen = static_cast<size_t>(readRomLe16(rom, entryOff + 2U));
    const size_t dataOff = static_cast<size_t>(readRomLe16(rom, entryOff + 4U));
    if ((dataOff > rom.size()) || (dataLen > (rom.size() - dataOff)))
        return false;
    if ((id == 'B') && (dataLen >= 4U))
        outSummary.biosVersion = readRomLe32(rom, dataOff);
    if ((id == 'D') && (dataLen >= 2U)) {
        const uint16_t dcbOff = readRomLe16(rom, dataOff);
        if (static_cast<size_t>(dcbOff) >= rom.size())
            return false;
        outSummary.dcbTableOffset = dcbOff;
    }
    return true;
}

/// @brief Decode `BIT` token entries extracting firmware version and `DCB` offset.
/// @param rom Source `ROM` byte span.
/// @param tokStart Byte offset of the first token entry.
/// @param tokSize Byte size of one token entry.
/// @param outSummary Destination summary updated with validated token data.
/// @return True when all declared token entries and referenced offsets fit inside `rom`.
/// @satisfies VICTORIOS-DRV-GK107GL-001-07
inline bool parseBitTokens(
    victorios::types::Span<const uint8_t> rom, size_t tokStart, size_t tokSize, NvidiaVbiosSummary& outSummary) noexcept
{
    if (outSummary.tokenCount > 32U)
        return false;
    const size_t count = static_cast<size_t>(outSummary.tokenCount);
    if ((tokSize < 6U) || (tokStart > rom.size()) || ((count > 0U) && (tokSize > ((rom.size() - tokStart) / count))))
        return false;
    for (size_t i = 0U; i < count; ++i) {
        if (!applyBitToken(rom, tokStart + (i * tokSize), outSummary))
            return false;
    }
    return true;
}

/// @brief Parse an untrusted `NVIDIA` `BIT` `VBIOS` `ROM` image without out-of-bounds reads.
/// @param rom Untrusted `ROM` byte span.
/// @param outSummary Receives decoded header and token offsets when valid.
/// @return True when `PCI` `ROM`, `BIT` signature, checksum, and tokens validate.
/// @satisfies VICTORIOS-DRV-GK107GL-001-05
inline bool parseNvidiaVbiosRom(victorios::types::Span<const uint8_t> rom, NvidiaVbiosSummary& outSummary) noexcept
{
    outSummary.valid           = false;
    outSummary.romBytes        = 0U;
    outSummary.bitHeaderOffset = 0U;
    outSummary.dcbTableOffset  = 0U;
    outSummary.biosVersion     = 0U;
    outSummary.tokenCount      = 0U;
    if ((rom.data() == nullptr) || (rom.size() < kMinNvidiaVbiosBytes) || (rom[0] != 0x55U) || (rom[1] != 0xAAU))
        return false;
    const size_t pcirOff = static_cast<size_t>(readRomLe16(rom, 0x18U));
    if ((pcirOff != 0U) && ((pcirOff > rom.size()) || ((rom.size() - pcirOff) < 4U)))
        return false;
    size_t bitOff = 0U;
    if (!findBitHeader(rom, bitOff))
        return false;
    const size_t hdrLen  = static_cast<size_t>(rom[bitOff + 8U]);
    const size_t tokSize = static_cast<size_t>(rom[bitOff + 9U]);
    const uint8_t tokCnt = rom[bitOff + 10U];
    if (!verifyBitHeaderChecksum(rom, bitOff, hdrLen))
        return false;
    outSummary.bitHeaderOffset = static_cast<uint16_t>(bitOff);
    outSummary.tokenCount      = tokCnt;
    if (!parseBitTokens(rom, bitOff + hdrLen, tokSize, outSummary)) {
        outSummary.valid           = false;
        outSummary.romBytes        = 0U;
        outSummary.bitHeaderOffset = 0U;
        outSummary.dcbTableOffset  = 0U;
        outSummary.biosVersion     = 0U;
        outSummary.tokenCount      = 0U;
        return false;
    }
    outSummary.valid    = true;
    outSummary.romBytes = rom.size();
    return true;
}

/// @brief Validated `UEFI` `GOP` scanout reservation preserved inside `BAR1` `VRAM`.
/// @satisfies VICTORIOS-DRV-GK107GL-001-06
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
/// @param vramApertureBytes Total mapped `VRAM` aperture size (`BAR1`).
/// @param outInfo Receives the validated reservation descriptor.
/// @return True when dimensions are non-zero and fit without overflow.
/// @satisfies VICTORIOS-DRV-GK107GL-001-06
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

} // namespace gpu::nvidia::gk107gl
