#include "storage/intel/c610_ahci/C610AhciTypes.hpp"

namespace storage::intel::c610_ahci {

/// @satisfies VICTORIOS-DRV-C610AHCI-001-04
bool isSupportedAhciId(uint16_t vendorId, uint16_t deviceId) noexcept
{
    if (vendorId != kIntelVendorId)
        return false;
    return (deviceId == kC610SsataDeviceId) || (deviceId == kC610SataDeviceId) || (deviceId == kIch9AhciDeviceId);
}

/// @satisfies VICTORIOS-DRV-C610AHCI-001-04
uint8_t maxPortsForAperture(uint32_t apertureBytes) noexcept
{
    if (apertureBytes < kMinAbarBytes)
        return 0U;
    if (apertureBytes < kStdAbarBytes)
        return kMaxPorts2k;
    return kMaxPorts4k;
}

/// @satisfies VICTORIOS-DRV-C610AHCI-001-04
uint32_t decodeAbarBar5(uint32_t rawBar5) noexcept
{
    // Reject I/O-space BARs (bit 0 set), unprogrammed zero bases, and misaligned apertures.
    if ((rawBar5 & 0x01U) != 0U)
        return 0U;
    const uint32_t base = rawBar5 & 0xFFFFFFF0U;
    if ((base == 0U) || ((base & (kMinAbarBytes - 1U)) != 0U))
        return 0U;
    return base;
}

/// @satisfies VICTORIOS-DRV-C610AHCI-001-04
uint32_t enableAhciCommandBits(uint32_t rawCmdStatus) noexcept
{
    return (rawCmdStatus & 0x0000FFFFU) | kPciCmdMemAndBusMaster;
}

/// @satisfies VICTORIOS-DRV-C610AHCI-002-05
bool isDmaRangeValid(uint64_t dmaPhys, uint64_t byteCount, uint32_t capReg) noexcept
{
    if ((dmaPhys == 0ULL) || (byteCount == 0ULL))
        return false;
    const uint64_t lastByte = dmaPhys + (byteCount - 1ULL);
    if (lastByte < dmaPhys)
        return false;
    const bool supports64Bit = (capReg & kCapS64a) != 0U;
    if (!supports64Bit && (lastByte > 0xFFFFFFFFULL))
        return false;
    return true;
}

/// @satisfies VICTORIOS-DRV-C610AHCI-002-05
bool computePortRegOffset(uint8_t portIndex, uint32_t portReg, uint32_t apertureBytes, uint32_t& outOffset) noexcept
{
    outOffset              = 0U;
    const uint8_t maxPorts = maxPortsForAperture(apertureBytes);
    if ((portIndex >= maxPorts) || (portReg > (kPortStride - 4U)) || ((portReg & 0x3U) != 0U))
        return false;
    const uint32_t offset = kPortBase + (static_cast<uint32_t>(portIndex) * kPortStride) + portReg;
    if (offset + 4U > apertureBytes)
        return false;
    outOffset = offset;
    return true;
}

/// @satisfies VICTORIOS-DRV-C610AHCI-002-05
bool isBiosHandoffComplete(uint32_t bohcReg) noexcept
{
    return (bohcReg & (kBohcBos | kBohcBb)) == 0U;
}

} // namespace storage::intel::c610_ahci
