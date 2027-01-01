#include "net/intel/i210/I210Types.hpp"

namespace net::intel::i210 {

/// @satisfies VICTORIOS-DRV-I210-001-04
bool isSupportedI210Id(uint16_t vendorId, uint16_t deviceId) noexcept
{
    if (vendorId != kIntelVendorId)
        return false;
    return (deviceId == kI210DeviceId) || (deviceId == kI211DeviceId) || (deviceId == kIgb82576DeviceId);
}

/// @satisfies VICTORIOS-DRV-I210-001-04
uint32_t decodeMmioBar(uint32_t rawBar, uint32_t minAlign) noexcept
{
    if (((rawBar & 0x01U) != 0U) || (minAlign == 0U) || ((minAlign & (minAlign - 1U)) != 0U))
        return 0U;
    const uint32_t base = rawBar & 0xFFFFFFF0U;
    if ((base == 0U) || ((base & (minAlign - 1U)) != 0U))
        return 0U;
    return base;
}

/// @satisfies VICTORIOS-DRV-I210-001-04
uint64_t decodeMmioBar64(uint32_t barLow, uint32_t barHigh, uint32_t minAlign) noexcept
{
    if (((barLow & 0x01U) != 0U) || (minAlign == 0U) || ((minAlign & (minAlign - 1U)) != 0U))
        return 0ULL;
    const uint64_t lowAddr = static_cast<uint64_t>(barLow & 0xFFFFFFF0U);
    const bool is64Bit     = (barLow & 0x06U) == 0x04U;
    const uint64_t addr    = is64Bit ? (lowAddr | (static_cast<uint64_t>(barHigh) << 32U)) : lowAddr;
    if ((addr == 0ULL) || ((addr & static_cast<uint64_t>(minAlign - 1U)) != 0ULL))
        return 0ULL;
    return addr;
}

/// @satisfies VICTORIOS-DRV-I210-002-05
bool isValidMacAddress(const uint8_t mac[6]) noexcept
{
    if (mac == nullptr)
        return false;
    // Reject multicast/broadcast addresses (LSB of first octet set).
    if ((static_cast<uint32_t>(mac[0]) & 0x01U) != 0U)
        return false;
    uint32_t anySet = 0U;
    for (size_t i = 0U; i < 6U; ++i)
        anySet |= static_cast<uint32_t>(mac[i]);
    return anySet != 0U;
}

/// @satisfies VICTORIOS-DRV-I210-002-05
bool isValidDmaRingLayout(uint64_t dmaPhys, size_t byteCount) noexcept
{
    if ((dmaPhys == 0ULL) || ((dmaPhys & 0x7FULL) != 0ULL) || (byteCount < kTotalDmaBytes))
        return false;
    const uint64_t lastByte = dmaPhys + (static_cast<uint64_t>(byteCount) - 1ULL);
    return lastByte >= dmaPhys;
}

/// @satisfies VICTORIOS-DRV-I210-002-05
bool isValidFrameLength(size_t len) noexcept
{
    return (len >= kMinFrameBytes) && (len <= kMaxFrameBytes);
}

} // namespace net::intel::i210
