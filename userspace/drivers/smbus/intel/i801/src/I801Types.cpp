#include "smbus/intel/i801/I801Types.hpp"

namespace smbus::intel::i801 {

/// @satisfies VICTORIOS-DRV-I801-001-04
bool isSupportedDeviceId(uint16_t vendorId, uint16_t deviceId) noexcept
{
    if (vendorId != kI801VendorId) {
        return false;
    }
    return (deviceId == kI801DeviceIdC610) || (deviceId == kI801DeviceIdIch9);
}

/// @satisfies VICTORIOS-DRV-I801-001-04
bool isValidIoBase(uint16_t ioBase) noexcept
{
    if (ioBase < kI801IoApertureBytes) {
        return false;
    }
    if ((static_cast<uint32_t>(ioBase) & ~kI801IoBarAlignMask) != 0U) {
        return false;
    }
    return ioBase <= kI801MaxValidIoBase;
}

/// @satisfies VICTORIOS-DRV-I801-001-04
uint16_t decodeIoBar4(uint32_t rawBar4) noexcept
{
    if ((rawBar4 & 0x01U) == 0U) {
        return 0U;
    }
    if ((rawBar4 & 0xFFFF0000U) != 0U) {
        return 0U;
    }
    const uint16_t base = static_cast<uint16_t>(rawBar4 & kI801IoBarAlignMask);
    return isValidIoBase(base) ? base : static_cast<uint16_t>(0U);
}

/// @satisfies VICTORIOS-DRV-I801-001-04
uint8_t sanitiseHostc(uint8_t rawHostc) noexcept
{
    const uint32_t clearMask = static_cast<uint32_t>(kHostcSmbSmiEn) | static_cast<uint32_t>(kHostcI2cEn);
    const uint32_t enabled   = static_cast<uint32_t>(rawHostc) | static_cast<uint32_t>(kHostcHstEn);
    return static_cast<uint8_t>(enabled & ~clearMask);
}

/// @satisfies VICTORIOS-DRV-I801-002-06
bool isValidTargetAddress(uint8_t targetAddr) noexcept
{
    return (targetAddr >= kSmbusMinTargetAddr) && (targetAddr <= kSmbusMaxTargetAddr);
}

/// @satisfies VICTORIOS-DRV-I801-002-06
bool isSpdWriteBlocked(uint8_t targetAddr, bool isWrite, bool spdWriteDisabled) noexcept
{
    if (!isWrite || !spdWriteDisabled) {
        return false;
    }
    return (targetAddr >= kSpdMinTargetAddr) && (targetAddr <= kSpdMaxTargetAddr);
}

/// @satisfies VICTORIOS-DRV-I801-002-06
uint8_t encodeTargetAddress(uint8_t targetAddr, bool isRead) noexcept
{
    const uint32_t readBit = isRead ? 1U : 0U;
    return static_cast<uint8_t>((static_cast<uint32_t>(targetAddr) << 1U) | readBit);
}

/// @satisfies VICTORIOS-DRV-I801-002-06
SmbusStatus classifyTransferStatus(uint8_t hstSts, uint8_t auxSts) noexcept
{
    const uint32_t h = static_cast<uint32_t>(hstSts);
    const uint32_t a = static_cast<uint32_t>(auxSts);
    if (((a & static_cast<uint32_t>(kAuxStsCrcErr)) != 0U) || ((h & static_cast<uint32_t>(kHstStsFailed)) != 0U)) {
        return SmbusStatus::PecOrKillError;
    }
    if ((h & static_cast<uint32_t>(kHstStsBusErr)) != 0U) {
        return SmbusStatus::BusCollision;
    }
    if ((h & static_cast<uint32_t>(kHstStsDevErr)) != 0U) {
        return SmbusStatus::DeviceError;
    }
    if ((h & static_cast<uint32_t>(kHstStsIntr)) != 0U) {
        return SmbusStatus::Ok;
    }
    return SmbusStatus::Timeout;
}

} // namespace smbus::intel::i801
