#include "ras/intel/xeon_pcu_ras/XeonPcuRasTypes.hpp"

namespace ras::intel::xeon_pcu_ras {

/// @satisfies VICTORIOS-DRV-XEONPCURAS-001-04
bool isSupportedPcuId(uint16_t vendorId, uint16_t deviceId) noexcept
{
    if (vendorId != kIntelVendorId)
        return false;
    return (deviceId == kPcu0DeviceId) || (deviceId == kPcu1DeviceId) || (deviceId == kPcu2DeviceId)
        || (deviceId == kPcu3DeviceId) || (deviceId == kPcu4DeviceId) || (deviceId == kPcu5DeviceId)
        || (deviceId == kPcu6DeviceId);
}

/// @satisfies VICTORIOS-DRV-XEONPCURAS-001-04
void decodeMcaErrSrcLog(uint32_t regVal, PcuResetCause& outCause) noexcept
{
    outCause.caterr        = (regVal & (1U << 31U)) != 0U;
    outCause.internalIerr  = (regVal & (1U << 29U)) != 0U;
    outCause.externalIerr  = (regVal & (1U << 28U)) != 0U;
    outCause.internalMcerr = (regVal & (1U << 27U)) != 0U;
    outCause.externalMcerr = (regVal & (1U << 26U)) != 0U;
    outCause.anyLatched    = outCause.caterr || outCause.internalIerr || outCause.externalIerr || outCause.internalMcerr
        || outCause.externalMcerr;
}

/// @satisfies VICTORIOS-DRV-XEONPCURAS-001-04
void decodeThermPowerStatus(uint32_t thermReg, uint32_t pwrReg, PcuThermalPowerFault& outFault) noexcept
{
    outFault.thermTrip         = (thermReg & (1U << 0U)) != 0U;
    outFault.procHot           = (thermReg & (1U << 1U)) != 0U;
    outFault.vrHot             = (thermReg & (1U << 2U)) != 0U;
    outFault.packageOverTemp   = (thermReg & (1U << 3U)) != 0U;
    outFault.powerLimitClipped = (pwrReg & (1U << 0U)) != 0U;
}

} // namespace ras::intel::xeon_pcu_ras
