#include "usb/generic/xhci/XhciTypes.hpp"

namespace usb::generic::xhci {

/// @satisfies VICTORIOS-DRV-XHCI-001-04
bool isXhciPciClass(uint32_t classRev) noexcept
{
    return ((classRev >> 8U) & 0x00FFFFFFU) == kPciClassXhci;
}

/// @satisfies VICTORIOS-DRV-XHCI-001-04
uint64_t decodeXhciBar0(uint32_t barLow, uint32_t barHigh) noexcept
{
    if ((barLow & 0x01U) != 0U)
        return 0ULL;
    const uint64_t lowAddr = static_cast<uint64_t>(barLow & 0xFFFFFFF0U);
    const bool is64Bit     = (barLow & 0x06U) == 0x04U;
    const uint64_t addr    = is64Bit ? (lowAddr | (static_cast<uint64_t>(barHigh) << 32U)) : lowAddr;
    if ((addr == 0ULL) || ((addr & static_cast<uint64_t>(kXhciBar0Bytes - 1U)) != 0ULL))
        return 0ULL;
    return addr;
}

/// @satisfies VICTORIOS-DRV-XHCI-002-05
uint32_t sanitisePortscWrite(uint32_t rawPortsc) noexcept
{
    return rawPortsc & kPortscPreserveMask;
}

/// @satisfies VICTORIOS-DRV-XHCI-002-05
bool validateXhciDmaLayout(uint64_t dmaPhys, size_t byteCount, uint32_t hccParams1) noexcept
{
    if ((dmaPhys == 0ULL) || ((dmaPhys & 0x3FULL) != 0ULL) || (byteCount < kXhciDmaBytes))
        return false;
    const uint64_t lastByte = dmaPhys + (static_cast<uint64_t>(byteCount) - 1ULL);
    if (lastByte < dmaPhys)
        return false;
    if (((hccParams1 & kHccAc64) == 0U) && (lastByte > 0xFFFFFFFFULL))
        return false;
    return true;
}

/// @satisfies VICTORIOS-DRV-XHCI-002-05
uint8_t decodeMaxSlots(uint32_t hcsParams1) noexcept
{
    return static_cast<uint8_t>(hcsParams1 & 0xFFU);
}

/// @satisfies VICTORIOS-DRV-XHCI-002-05
uint8_t decodeMaxPorts(uint32_t hcsParams1, uint32_t opBase) noexcept
{
    const uint32_t rawPorts = (hcsParams1 >> 24U) & 0xFFU;
    const uint32_t portArea = opBase + kOpRegPortBase;
    if (portArea >= kXhciBar0Bytes)
        return 0U;
    const uint32_t fitPorts = (kXhciBar0Bytes - portArea) / kOpPortStride;
    return static_cast<uint8_t>((rawPorts < fitPorts) ? rawPorts : fitPorts);
}

} // namespace usb::generic::xhci
