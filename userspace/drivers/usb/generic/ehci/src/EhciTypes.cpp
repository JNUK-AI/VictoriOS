#include "usb/generic/ehci/EhciTypes.hpp"

namespace usb::generic::ehci {

/// @satisfies VICTORIOS-DRV-EHCI-001-04
bool isEhciPciClass(uint32_t classRev) noexcept
{
    return ((classRev >> 8U) & 0x00FFFFFFU) == kPciClassEhci;
}

/// @satisfies VICTORIOS-DRV-EHCI-001-04
uint32_t decodeEhciBar0(uint32_t rawBar0) noexcept
{
    if (((rawBar0 & 0x01U) != 0U) || ((rawBar0 & 0x06U) == 0x04U))
        return 0U;
    const uint32_t base = rawBar0 & 0xFFFFFFF0U;
    if ((base == 0U) || ((base & (kEhciBar0Bytes - 1U)) != 0U))
        return 0U;
    return base;
}

/// @satisfies VICTORIOS-DRV-EHCI-001-04
uint64_t decodeEhciBar0_64(uint32_t barLow, uint32_t barHigh) noexcept
{
    if ((barLow & 0x01U) != 0U)
        return 0ULL;
    const uint64_t lowAddr = static_cast<uint64_t>(barLow & 0xFFFFFFF0U);
    const bool is64Bit     = (barLow & 0x06U) == 0x04U;
    const uint64_t addr    = is64Bit ? (lowAddr | (static_cast<uint64_t>(barHigh) << 32U)) : lowAddr;
    if ((addr == 0ULL) || ((addr & static_cast<uint64_t>(kEhciBar0Bytes - 1U)) != 0ULL))
        return 0ULL;
    return addr;
}

/// @satisfies VICTORIOS-DRV-EHCI-002-05
uint32_t sanitiseEhciPortsc(uint32_t rawPortsc) noexcept
{
    return rawPortsc & ~kPortscChangeMask;
}

/// @satisfies VICTORIOS-DRV-EHCI-002-05
uint8_t extractEhciEecpOffset(uint32_t hccParams) noexcept
{
    const uint8_t eecp = static_cast<uint8_t>((hccParams >> 8U) & 0xFFU);
    return (eecp >= 0x40U) ? static_cast<uint8_t>(static_cast<uint32_t>(eecp) & 0xFCU) : static_cast<uint8_t>(0U);
}

/// @satisfies VICTORIOS-DRV-EHCI-002-05
bool isValidEhciDma(uint64_t dmaPhys, size_t byteCount, uint32_t hccParams) noexcept
{
    if ((dmaPhys == 0ULL) || ((dmaPhys & 0xFFFULL) != 0ULL) || (byteCount < kEhciDmaBytes))
        return false;
    const uint64_t lastByte = dmaPhys + (static_cast<uint64_t>(byteCount) - 1ULL);
    if ((lastByte < dmaPhys) || ((dmaPhys >> 32U) != (lastByte >> 32U)))
        return false;
    if (((hccParams & kHcc64Bit) == 0U) && (lastByte > 0xFFFFFFFFULL))
        return false;
    return true;
}

/// @brief Validate `EHCI` endpoint field ranges and speed-specific rules.
/// @param cfg Candidate endpoint characteristics descriptor.
/// @return True when every field satisfies `EHCI` `QH` constraints.
/// @satisfies VICTORIOS-DRV-EHCI-002-05
static bool isValidEhciEndpointConfig(const EhciEndpointConfig& cfg) noexcept
{
    const bool basicOk = (cfg.deviceAddr <= 127U) && (cfg.endpointNum <= 15U) && (cfg.speed <= 2U)
        && (cfg.maxPacketSize > 0U) && (cfg.maxPacketSize <= 1024U) && (cfg.mult > 0U) && (cfg.mult <= 3U);
    if (!basicOk || (cfg.hubAddr > 127U) || (cfg.hubPort > 127U))
        return false;
    if (cfg.speed == 2U)
        return !cfg.controlEndpoint;
    return (cfg.hubAddr != 0U) && (cfg.hubPort != 0U);
}

/// @satisfies VICTORIOS-DRV-EHCI-002-09
bool encodeEhciQhEndpoint(
    const EhciEndpointConfig& cfg, bool reclaimHead, uint32_t& outEpChars, uint32_t& outEpCaps) noexcept
{
    outEpChars = 0U;
    outEpCaps  = 0U;
    if (!isValidEhciEndpointConfig(cfg))
        return false;
    uint32_t chars = static_cast<uint32_t>(cfg.deviceAddr) | (static_cast<uint32_t>(cfg.endpointNum) << 8U)
        | (static_cast<uint32_t>(cfg.speed) << 12U) | (static_cast<uint32_t>(cfg.maxPacketSize) << 16U);
    if (cfg.dataToggleControl)
        chars |= 1U << 14U;
    if (reclaimHead)
        chars |= 1U << 15U;
    if (cfg.controlEndpoint)
        chars |= 1U << 27U;
    outEpChars = chars;
    outEpCaps  = (static_cast<uint32_t>(cfg.hubAddr) << 16U) | (static_cast<uint32_t>(cfg.hubPort) << 23U)
        | (static_cast<uint32_t>(cfg.mult) << 30U);
    return true;
}

/// @brief Validate non-zero `QTD` transfer range against five-page and `AC64` limits.
/// @param bufPhys Physical starting address of the transfer buffer.
/// @param byteCount Non-zero transfer byte length.
/// @param ac64 True when the controller advertises `HCCPARAMS.AC64`.
/// @return True when the range fits without overflow or 32-bit truncation.
/// @satisfies VICTORIOS-DRV-EHCI-002-05
static bool isEhciQtdRangeValid(uint64_t bufPhys, uint32_t byteCount, bool ac64) noexcept
{
    const uint64_t maxBytes = (4096ULL - (bufPhys & 0xFFFULL)) + (4ULL * 4096ULL);
    if ((bufPhys == 0ULL) || (static_cast<uint64_t>(byteCount) > maxBytes))
        return false;
    const uint64_t lastByte = bufPhys + (static_cast<uint64_t>(byteCount) - 1ULL);
    return (lastByte >= bufPhys) && (ac64 || (lastByte <= 0xFFFFFFFFULL));
}

/// @satisfies VICTORIOS-DRV-EHCI-002-09
bool populateEhciQtdBuffers(
    uint64_t bufPhys, uint32_t byteCount, bool ac64, uint32_t (&outBuf)[5], uint32_t (&outExt)[5]) noexcept
{
    for (size_t i = 0U; i < kEhciMaxQtdPages; ++i) {
        outBuf[i] = 0U;
        outExt[i] = 0U;
    }
    if (byteCount == 0U)
        return true;
    if (!isEhciQtdRangeValid(bufPhys, byteCount, ac64))
        return false;
    const uint64_t firstOffset = bufPhys & 0xFFFULL;
    uint64_t pageBase          = bufPhys & ~0xFFFULL;
    uint64_t remain            = static_cast<uint64_t>(byteCount);
    for (size_t i = 0U; (i < kEhciMaxQtdPages) && (remain > 0ULL); ++i) {
        const uint64_t addr  = (i == 0U) ? bufPhys : pageBase;
        const uint64_t chunk = (i == 0U) ? (4096ULL - firstOffset) : 4096ULL;
        outBuf[i]            = static_cast<uint32_t>(addr & 0xFFFFFFFFULL);
        outExt[i]            = static_cast<uint32_t>(addr >> 32U);
        remain               = (remain > chunk) ? (remain - chunk) : 0ULL;
        pageBase += 4096ULL;
    }
    return true;
}

} // namespace usb::generic::ehci
