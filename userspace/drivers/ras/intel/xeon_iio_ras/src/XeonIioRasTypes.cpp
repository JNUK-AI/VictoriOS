#include "ras/intel/xeon_iio_ras/XeonIioRasTypes.hpp"

namespace ras::intel::xeon_iio_ras {

/// @satisfies VICTORIOS-DRV-XEONIIORAS-001-04
bool isSupportedIioRasId(uint16_t vendorId, uint16_t deviceId) noexcept
{
    return (vendorId == kIntelVendorId) && (deviceId == kXeonIioRasDeviceId);
}

/// @satisfies VICTORIOS-DRV-XEONIIORAS-001-04
IioRootCause classifyIioRootCause(
    uint32_t gferrst, uint32_t gnerrst, uint32_t vtdUncErr, uint32_t aerUncorr, uint32_t aerCorr) noexcept
{
    if ((aerUncorr & (1U << 5U)) != 0U)
        return IioRootCause::LinkDown;
    if ((aerUncorr & (1U << 12U)) != 0U)
        return IioRootCause::PoisonedTlp;
    if ((aerUncorr & (1U << 14U)) != 0U)
        return IioRootCause::CompletionTimeout;
    if ((aerUncorr & (1U << 18U)) != 0U)
        return IioRootCause::MalformedTlp;
    if (vtdUncErr != 0U)
        return IioRootCause::VtdFault;
    if ((gferrst != 0U) || (gnerrst != 0U) || (aerUncorr != 0U) || (aerCorr != 0U))
        return IioRootCause::Other;
    return IioRootCause::None;
}

/// @satisfies VICTORIOS-DRV-XEONIIORAS-001-04
IioFaultSeverity classifyIioSeverity(
    uint32_t gferrst, uint32_t gnerrst, uint32_t vtdUncErr, uint32_t aerUncorr, uint32_t aerCorr) noexcept
{
    if ((gferrst != 0U) || ((aerUncorr & ((1U << 5U) | (1U << 18U))) != 0U))
        return IioFaultSeverity::Fatal;
    if ((gnerrst != 0U) || (vtdUncErr != 0U) || (aerUncorr != 0U))
        return IioFaultSeverity::NonFatal;
    if (aerCorr != 0U)
        return IioFaultSeverity::Correctable;
    return IioFaultSeverity::None;
}

} // namespace ras::intel::xeon_iio_ras
