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
    const uint32_t raw = hcsParams1 & 0xFFU;
    if (raw == 0U)
        return 0U;
    return (raw > static_cast<uint32_t>(kMaxDcbaaSlots)) ? kMaxDcbaaSlots : static_cast<uint8_t>(raw);
}

/// @satisfies VICTORIOS-DRV-XHCI-002-09
bool validateXhciMmioOffsets(uint32_t rawCapLen, uint32_t rawRtsoff, uint32_t rawDboff, uint8_t maxSlots) noexcept
{
    if ((maxSlots == 0U) || (maxSlots > kMaxDcbaaSlots))
        return false;
    const uint32_t opBase = rawCapLen & 0xFFU;
    if ((opBase < 0x20U) || ((opBase & 0x3U) != 0U) || (opBase > (kXhciBar0Bytes - kOpRegPortBase)))
        return false;
    const uint32_t opEnd = opBase + kXhciMinWindowBytes;
    if (((rawRtsoff & 0x1FU) != 0U) || (rawRtsoff < opEnd) || (rawRtsoff > (kXhciBar0Bytes - kXhciMinWindowBytes)))
        return false;
    const uint32_t dbBytes = (static_cast<uint32_t>(maxSlots) + 1U) * 4U;
    if (((rawDboff & 0x3U) != 0U) || (rawDboff < opEnd) || (rawDboff > (kXhciBar0Bytes - dbBytes)))
        return false;
    return true;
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

/// @satisfies VICTORIOS-DRV-XHCI-002-08
uint16_t decodeMaxScratchpadBuffers(uint32_t hcsParams2) noexcept
{
    const uint32_t hi = (hcsParams2 >> 21U) & 0x1FU;
    const uint32_t lo = (hcsParams2 >> 27U) & 0x1FU;
    return static_cast<uint16_t>((hi << 5U) | lo);
}

/// @brief Verify scratchpad physical address alignment and `AC64` range bounds.
/// @param pool Candidate scratchpad array and page descriptor.
/// @param requiredCount Required count decoded from `HCSPARAMS2`.
/// @param hccParams1 Raw `HCCPARAMS1` register word.
/// @return True when both ranges are non-zero, aligned, overflow-free, and addressable.
/// @satisfies VICTORIOS-DRV-XHCI-002-08
static bool isScratchpadRangeValid(const XhciScratchpadPool& pool, uint16_t requiredCount, uint32_t hccParams1) noexcept
{
    if ((pool.arrayPhys == 0ULL) || ((pool.arrayPhys & 0x3FULL) != 0ULL))
        return false;
    if ((pool.pagesPhys == 0ULL) || ((pool.pagesPhys & 0xFFFULL) != 0ULL))
        return false;
    const uint64_t arrayLast = pool.arrayPhys + ((static_cast<uint64_t>(requiredCount) * sizeof(uint64_t)) - 1ULL);
    const uint64_t pagesLast = pool.pagesPhys + ((static_cast<uint64_t>(requiredCount) * 4096ULL) - 1ULL);
    if ((arrayLast < pool.arrayPhys) || (pagesLast < pool.pagesPhys))
        return false;
    return ((hccParams1 & kHccAc64) != 0U) || ((arrayLast <= 0xFFFFFFFFULL) && (pagesLast <= 0xFFFFFFFFULL));
}

/// @satisfies VICTORIOS-DRV-XHCI-002-08
bool validateScratchpadPool(const XhciScratchpadPool& pool, uint16_t requiredCount, uint32_t hccParams1) noexcept
{
    if (requiredCount == 0U)
        return true;
    if ((pool.pageCount < requiredCount) || (pool.arrayVirt == nullptr) || (pool.pagesVirt == nullptr))
        return false;
    return isScratchpadRangeValid(pool, requiredCount, hccParams1);
}

} // namespace usb::generic::xhci
