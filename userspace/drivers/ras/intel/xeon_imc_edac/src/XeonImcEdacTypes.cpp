#include "ras/intel/xeon_imc_edac/XeonImcEdacTypes.hpp"

namespace ras::intel::xeon_imc_edac {

/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-001-04
bool isSupportedImcId(uint16_t vendorId, uint16_t deviceId) noexcept
{
    if (vendorId != kIntelVendorId)
        return false;
    return (deviceId == kMc0TaDeviceId) || (deviceId == kMc1TaDeviceId) || (deviceId == kMc0Ch0ErrDeviceId)
        || (deviceId == kMc0Ch1ErrDeviceId) || (deviceId == kMc1Ch0ErrDeviceId) || (deviceId == kMc1Ch1ErrDeviceId);
}

/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-001-04
bool decodeTadChannel(uint32_t tadWayness, uint64_t physAddr, uint8_t& outChannel) noexcept
{
    outChannel            = 0U;
    const uint32_t chWays = ((tadWayness >> 3U) & 0x3U) + 1U;
    const uint32_t baseCh = tadWayness & 0x3U;
    if (chWays > 4U)
        return false;
    const uint64_t lineIdx = physAddr >> 6U;
    outChannel             = static_cast<uint8_t>((baseCh + (lineIdx % chWays)) & 0x3U);
    return true;
}

/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-001-04
void decodeCorrErrCnt(uint32_t regVal, uint16_t& outEven, uint16_t& outOdd, bool& outOverflow) noexcept
{
    outEven     = static_cast<uint16_t>(regVal & 0x7FFFU);
    outOdd      = static_cast<uint16_t>((regVal >> 16U) & 0x7FFFU);
    outOverflow = ((regVal & 0x80008000U) != 0U);
}

/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-001-04
void decodeDimmTempStatus(uint32_t regVal, uint8_t& outTempC, bool& outOverTemp, bool& outThrottled) noexcept
{
    outTempC     = static_cast<uint8_t>(regVal & 0xFFU);
    outOverTemp  = (regVal & (1U << 16U)) != 0U;
    outThrottled = (regVal & (1U << 17U)) != 0U;
}

} // namespace ras::intel::xeon_imc_edac
