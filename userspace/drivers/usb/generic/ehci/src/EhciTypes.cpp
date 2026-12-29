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
    if ((rawBar0 & 0x01U) != 0U)
        return 0U;
    const uint32_t base = rawBar0 & 0xFFFFFFF0U;
    if ((base == 0U) || ((base & (kEhciBar0Bytes - 1U)) != 0U))
        return 0U;
    return base;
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
    if (lastByte < dmaPhys)
        return false;
    if (((hccParams & kHcc64Bit) == 0U) && (lastByte > 0xFFFFFFFFULL))
        return false;
    return true;
}

} // namespace usb::generic::ehci
