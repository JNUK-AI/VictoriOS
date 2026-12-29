#include "audio/generic/hda/HdaTypes.hpp"

namespace audio::generic::hda {

/// @satisfies VICTORIOS-DRV-HDA-001-04
bool isHdaPciClass(uint32_t classRev) noexcept
{
    const uint32_t cls = (classRev >> 8U) & 0x00FFFFFFU;
    return (cls == kPciClassHda) || (cls == kPciClassHdaAlt);
}

/// @satisfies VICTORIOS-DRV-HDA-001-04
uint64_t decodeHdaBar0(uint32_t barLow, uint32_t barHigh) noexcept
{
    if ((barLow & 0x01U) != 0U)
        return 0ULL;
    const uint64_t lowAddr = static_cast<uint64_t>(barLow & 0xFFFFFFF0U);
    const bool is64Bit     = (barLow & 0x06U) == 0x04U;
    const uint64_t addr    = is64Bit ? (lowAddr | (static_cast<uint64_t>(barHigh) << 32U)) : lowAddr;
    if ((addr == 0ULL) || ((addr & static_cast<uint64_t>(kHdaBar0Bytes - 1U)) != 0ULL))
        return 0ULL;
    return addr;
}

/// @satisfies VICTORIOS-DRV-HDA-002-05
bool encodeCodecVerb(uint8_t codecAddr, uint8_t nodeId, uint32_t payload20, uint32_t& outVerb) noexcept
{
    outVerb = 0U;
    if ((codecAddr >= 15U) || (nodeId >= 128U) || ((payload20 & ~0x000FFFFFU) != 0U))
        return false;
    outVerb = (static_cast<uint32_t>(codecAddr) << 28U) | (static_cast<uint32_t>(nodeId) << 20U) | payload20;
    return true;
}

/// @satisfies VICTORIOS-DRV-HDA-002-05
bool encodePcmFormat(uint32_t sampleRateHz, uint8_t channels, uint8_t bitsPerSample, uint16_t& outFormat) noexcept
{
    outFormat = 0U;
    if ((channels == 0U) || (channels > 8U))
        return false;
    uint32_t base = 0U;
    if (sampleRateHz == 48000U)
        base = 0U;
    else if (sampleRateHz == 44100U)
        base = 1U << 14U;
    else
        return false;
    uint32_t bitsField = 0U;
    if (bitsPerSample == 16U)
        bitsField = 1U << 4U;
    else if (bitsPerSample == 24U)
        bitsField = 3U << 4U;
    else if (bitsPerSample == 32U)
        bitsField = 4U << 4U;
    else
        return false;
    outFormat = static_cast<uint16_t>(base | bitsField | (static_cast<uint32_t>(channels) - 1U));
    return true;
}

/// @satisfies VICTORIOS-DRV-HDA-002-05
bool validateHdaDmaLayout(uint64_t dmaPhys, size_t byteCount, uint32_t gcap) noexcept
{
    if ((dmaPhys == 0ULL) || ((dmaPhys & 0x7FULL) != 0ULL) || (byteCount < kHdaDmaBytes))
        return false;
    const uint64_t lastByte = dmaPhys + (static_cast<uint64_t>(byteCount) - 1ULL);
    if (lastByte < dmaPhys)
        return false;
    if (((gcap & kGcap64Ok) == 0U) && (lastByte > 0xFFFFFFFFULL))
        return false;
    return true;
}

/// @satisfies VICTORIOS-DRV-HDA-002-07
bool isUnsolicitedRirbEntry(uint64_t rirbEntry) noexcept
{
    const uint32_t respEx = static_cast<uint32_t>(rirbEntry >> 32U);
    return (respEx & kRirbExUnsol) != 0U;
}

/// @satisfies VICTORIOS-DRV-HDA-002-07
bool isMatchingSolicitedResponse(uint64_t rirbEntry, uint8_t expectedCodecAddr) noexcept
{
    if (expectedCodecAddr >= 15U)
        return false;
    const uint32_t respEx = static_cast<uint32_t>(rirbEntry >> 32U);
    if ((respEx & kRirbExUnsol) != 0U)
        return false;
    return (respEx & kRirbExCodecMask) == static_cast<uint32_t>(expectedCodecAddr);
}

} // namespace audio::generic::hda
