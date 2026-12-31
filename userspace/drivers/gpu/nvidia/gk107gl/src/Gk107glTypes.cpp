#include "gpu/nvidia/gk107gl/Gk107glTypes.hpp"

namespace gpu::nvidia::gk107gl {

/// @satisfies VICTORIOS-DRV-GK107GL-001-04
bool isSupportedGk107glId(uint16_t vendorId, uint16_t deviceId) noexcept
{
    if (vendorId != kNvidiaVendorId)
        return false;
    return (deviceId == kGridK1DeviceId) || (deviceId == kQuadroK600DeviceId) || (deviceId == kQuadroK2000DeviceId);
}

/// @satisfies VICTORIOS-DRV-GK107GL-001-04
bool isNvidiaGpuPciClass(uint32_t classRev) noexcept
{
    const uint32_t cls = (classRev >> 8U) & 0x00FFFFFFU;
    return (cls == 0x00030000U) || (cls == 0x00030200U) || (cls == 0x00038000U);
}

/// @satisfies VICTORIOS-DRV-GK107GL-001-04
uint64_t decodeNvidiaBar(uint32_t barLow, uint32_t barHigh, uint64_t minAlign) noexcept
{
    if (((barLow & 0x01U) != 0U) || (minAlign == 0ULL) || ((minAlign & (minAlign - 1ULL)) != 0ULL))
        return 0ULL;
    const uint64_t lowAddr = static_cast<uint64_t>(barLow & 0xFFFFFFF0U);
    const bool is64Bit     = (barLow & 0x06U) == 0x04U;
    const uint64_t addr    = is64Bit ? (lowAddr | (static_cast<uint64_t>(barHigh) << 32U)) : lowAddr;
    if ((addr == 0ULL) || ((addr & (minAlign - 1ULL)) != 0ULL))
        return 0ULL;
    return addr;
}

/// @satisfies VICTORIOS-DRV-GK107GL-001-04
bool isGk107Boot0(uint32_t boot0) noexcept
{
    return (boot0 & kGk107ChipIdMask) == kGk107ChipIdValue;
}

} // namespace gpu::nvidia::gk107gl
