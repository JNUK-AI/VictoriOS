#pragma once

#include "ras/intel/xeon_iio_ras/XeonIioRasTypes.hpp"
#include "victorios/hal/Pci.hpp"
#include "victorios/hal/PcieEcam.hpp"

#include <stddef.h>
#include <stdint.h>

namespace ras::intel::xeon_iio_ras {

/// @brief Probe one `PCI` `BDF` slot for the Intel Xeon E5 v4 `IIO` `RAS` function (`00:05.2`).
/// @tparam PciIo 32-bit `PCI` configuration transport satisfying `PortIo32Device`.
/// @param bus Zero-based `PCI` bus number.
/// @param device Zero-based `PCI` device slot `[0..31]`.
/// @param function Zero-based `PCI` function index `[0..7]`.
/// @param outInfo Populated metadata record on match.
/// @return True when `8086:6f2a` with class `0x088000` is discovered.
/// @satisfies VICTORIOS-DRV-XEONIIORAS-002-01
template <victorios::hal::PortIo32Device PciIo>
bool probeXeonIioRasPci(uint8_t bus, uint8_t device, uint8_t function, XeonIioRasDeviceInfo& outInfo) noexcept
{
    outInfo.bus      = 0U;
    outInfo.device   = 0U;
    outInfo.function = 0U;
    outInfo.vendorId = 0U;
    outInfo.deviceId = 0U;
    if ((device >= 32U) || (function >= 8U))
        return false;
    using Pci             = victorios::hal::PciConfigSpace<PciIo>;
    const uint32_t ids    = Pci::readConfig32(bus, device, function, kPciRegVendorDevice);
    const uint16_t vendor = static_cast<uint16_t>(ids & 0xFFFFU);
    const uint16_t devId  = static_cast<uint16_t>(ids >> 16U);
    if (!isSupportedIioRasId(vendor, devId))
        return false;
    const uint32_t cls = (Pci::readConfig32(bus, device, function, kPciRegClassRev) >> 8U) & 0x00FFFFFFU;
    if (cls != kPciClassSystemPeripheral)
        return false;
    outInfo.bus      = bus;
    outInfo.device   = device;
    outInfo.function = function;
    outInfo.vendorId = vendor;
    outInfo.deviceId = devId;
    return true;
}

/// @brief Freestanding Xeon E5 v4 `IIO` `RAS` and `PCI` Express `AER` fault-attribution driver.
/// @tparam Mmio 32-bit `MMIO` transport accessing the mapped `ECAM` window.
/// @satisfies VICTORIOS-DRV-XEONIIORAS-002-01
template <victorios::hal::MmioDevice Mmio> class XeonIioRasDriver final {
public:
    /// @brief Construct an unready `IIO` `RAS` driver instance.
    constexpr XeonIioRasDriver() noexcept = default;

    /// @brief Bind the driver to a validated `ECAM` segment and `00:05.2` coordinate.
    /// @param seg Parsed `ACPI` `MCFG` segment covering bus `00`.
    /// @param ecamVirtBase Mapped virtual base address of `seg`.
    /// @param info Validated `IIO` `RAS` controller descriptor.
    /// @param mappedBytes Mapped `ECAM` byte size (`0` defaults to full segment span).
    /// @return `IioRasStatus::Ok` on success, or `InvalidArgument`.
    /// @satisfies VICTORIOS-DRV-XEONIIORAS-002-01
    IioRasStatus initialize(const victorios::hal::McfgSegment& seg, uintptr_t ecamVirtBase,
        const XeonIioRasDeviceInfo& info, size_t mappedBytes = 0U) noexcept
    {
        m_ready = false;
        if ((ecamVirtBase == 0U) || (info.device >= 32U) || (info.function >= 8U)
            || !isSupportedIioRasId(info.vendorId, info.deviceId) || (info.bus < seg.startBus)
            || (info.bus > seg.endBus)) {
            return IioRasStatus::InvalidArgument;
        }
        const size_t endBusPlus1 = static_cast<size_t>(seg.endBus) + 1U;
        const size_t segBytes    = (endBusPlus1 - static_cast<size_t>(seg.startBus)) * 0x100000U;
        m_mappedBytes            = (mappedBytes == 0U) ? segBytes : mappedBytes;
        m_seg                    = seg;
        m_ecamVirtBase           = ecamVirtBase;
        m_iioBdf                 = victorios::hal::PciBdf { seg.segmentGroup, info.bus, info.device, info.function };
        if (!inMappedAperture(m_iioBdf))
            return IioRasStatus::InvalidArgument;
        m_ready = true;
        return IioRasStatus::Ok;
    }

    /// @brief Snapshot `IIO` global errors and correlate optional root-port `AER` status.
    /// @param rootPortBdf Root port or endpoint `BDF` to inspect for `AER`.
    /// @param outReport Receives correlated faulting `BDF`, severity, and root cause.
    /// @return `IioRasStatus::Ok`, `NotReady`, or `AccessError`.
    /// @satisfies VICTORIOS-DRV-XEONIIORAS-002-02
    IioRasStatus captureAttribution(
        const victorios::hal::PciBdf& rootPortBdf, IioFaultAttribution& outReport) const noexcept
    {
        outReport.bus           = 0U;
        outReport.device        = 0U;
        outReport.function      = 0U;
        outReport.severity      = IioFaultSeverity::None;
        outReport.rootCause     = IioRootCause::None;
        outReport.gferrst       = 0U;
        outReport.gnerrst       = 0U;
        outReport.vtdUncErr     = 0U;
        outReport.aerUncorr     = 0U;
        outReport.aerCorr       = 0U;
        outReport.rootErrStatus = 0U;
        if (!m_ready || !inMappedAperture(rootPortBdf))
            return IioRasStatus::NotReady;
        using Ecam       = victorios::hal::PcieEcamSpace<Mmio>;
        uint32_t gferrst = 0U;
        uint32_t gnerrst = 0U;
        uint32_t vtdUnc  = 0U;
        if (!Ecam::readConfig32(m_seg, m_ecamVirtBase, m_iioBdf, kRegGferrst, gferrst)
            || !Ecam::readConfig32(m_seg, m_ecamVirtBase, m_iioBdf, kRegGnerrst, gnerrst)
            || !Ecam::readConfig32(m_seg, m_ecamVirtBase, m_iioBdf, kRegVtUncErrSts, vtdUnc)) {
            return IioRasStatus::AccessError;
        }
        victorios::hal::AerSnapshot aer {};
        uint16_t aerOff = 0U;
        if (Ecam::findExtendedCapability(
                m_seg, m_ecamVirtBase, rootPortBdf, victorios::hal::kPcieExtCapIdAer, aerOff)) {
            (void)victorios::hal::PcieAerInspector::readSnapshot<Mmio>(m_seg, m_ecamVirtBase, rootPortBdf, aerOff, aer);
        }
        // PCIe Base Spec 7.8.4.12: upper 16 bits hold ERR_FATAL/NONFATAL source, lower 16 bits hold ERR_COR source.
        const uint32_t uncSrc   = aer.valid ? ((aer.errSrcId >> 16U) & 0xFFFFU) : 0U;
        const uint32_t corSrc   = aer.valid ? (aer.errSrcId & 0xFFFFU) : 0U;
        const bool useUnc       = (aer.uncorrStatus != 0U) && (uncSrc != 0U);
        const bool useCor       = !useUnc && (aer.corrStatus != 0U) && (corSrc != 0U);
        const uint32_t srcId    = useUnc ? uncSrc : (useCor ? corSrc : 0U);
        const bool hasSrc       = useUnc || useCor;
        outReport.bus           = hasSrc ? static_cast<uint8_t>((srcId >> 8U) & 0xFFU) : rootPortBdf.bus;
        outReport.device        = hasSrc ? static_cast<uint8_t>((srcId >> 3U) & 0x1FU) : rootPortBdf.device;
        outReport.function      = hasSrc ? static_cast<uint8_t>(srcId & 0x07U) : rootPortBdf.function;
        outReport.gferrst       = gferrst;
        outReport.gnerrst       = gnerrst;
        outReport.vtdUncErr     = vtdUnc;
        outReport.aerUncorr     = aer.uncorrStatus;
        outReport.aerCorr       = aer.corrStatus;
        outReport.rootErrStatus = aer.rootErrStatus;
        outReport.severity      = classifyIioSeverity(gferrst, gnerrst, vtdUnc, aer.uncorrStatus, aer.corrStatus);
        outReport.rootCause     = classifyIioRootCause(gferrst, gnerrst, vtdUnc, aer.uncorrStatus, aer.corrStatus);
        return IioRasStatus::Ok;
    }

    /// @brief Clear latched `IIO`, `VT-d`, and `AER` error bits via write-one-to-clear writes.
    /// @param rootPortBdf Root port or endpoint `BDF` owning the latched `AER` bits.
    /// @param report Previously captured attribution report identifying bits to clear.
    /// @return `IioRasStatus::Ok`, `NotReady`, or `AccessError`.
    /// @satisfies VICTORIOS-DRV-XEONIIORAS-002-03
    IioRasStatus clearErrors(
        const victorios::hal::PciBdf& rootPortBdf, const IioFaultAttribution& report) const noexcept
    {
        if (!m_ready || !inMappedAperture(rootPortBdf))
            return IioRasStatus::NotReady;
        using Ecam = victorios::hal::PcieEcamSpace<Mmio>;
        if ((report.gferrst != 0U)
            && !Ecam::writeConfig32(m_seg, m_ecamVirtBase, m_iioBdf, kRegGferrst, report.gferrst))
            return IioRasStatus::AccessError;
        if ((report.gnerrst != 0U)
            && !Ecam::writeConfig32(m_seg, m_ecamVirtBase, m_iioBdf, kRegGnerrst, report.gnerrst))
            return IioRasStatus::AccessError;
        if ((report.vtdUncErr != 0U)
            && !Ecam::writeConfig32(m_seg, m_ecamVirtBase, m_iioBdf, kRegVtUncErrSts, report.vtdUncErr)) {
            return IioRasStatus::AccessError;
        }
        uint16_t aerOff = 0U;
        if (Ecam::findExtendedCapability(
                m_seg, m_ecamVirtBase, rootPortBdf, victorios::hal::kPcieExtCapIdAer, aerOff)) {
            victorios::hal::AerSnapshot snap {};
            snap.capOffset     = aerOff;
            snap.uncorrStatus  = report.aerUncorr;
            snap.corrStatus    = report.aerCorr;
            snap.rootErrStatus = report.rootErrStatus;
            snap.valid         = true;
            if (!victorios::hal::PcieAerInspector::clearErrors<Mmio>(m_seg, m_ecamVirtBase, rootPortBdf, snap))
                return IioRasStatus::AccessError;
        }
        return IioRasStatus::Ok;
    }

    /// @brief Report whether the driver is bound and ready.
    /// @return True after `initialize()` returns `IioRasStatus::Ok`.
    /// @satisfies VICTORIOS-DRV-XEONIIORAS-002-01
    bool isReady() const noexcept
    {
        return m_ready;
    }

private:
    /// @brief Check whether `bdf`'s `4 kB` `ECAM` page lies inside `m_mappedBytes`.
    /// @param bdf Target PCIe coordinate.
    /// @return True when `[offset, offset + 4096)` fits inside the mapped window.
    bool inMappedAperture(const victorios::hal::PciBdf& bdf) const noexcept
    {
        if ((bdf.bus < m_seg.startBus) || (bdf.bus > m_seg.endBus) || (bdf.device >= 32U) || (bdf.function >= 8U))
            return false;
        const size_t off = (static_cast<size_t>(bdf.bus - m_seg.startBus) << 20U)
            | (static_cast<size_t>(bdf.device) << 15U) | (static_cast<size_t>(bdf.function) << 12U);
        return (m_mappedBytes >= 4096U) && (off <= (m_mappedBytes - 4096U));
    }

    /// @brief Bound `MCFG` segment allocation descriptor.
    victorios::hal::McfgSegment m_seg {};
    /// @brief Mapped virtual base address of `ECAM`.
    uintptr_t m_ecamVirtBase { 0U };
    /// @brief Mapped byte size of the `ECAM` window.
    size_t m_mappedBytes { 0U };
    /// @brief Validated `BDF` coordinate of `00:05.2`.
    victorios::hal::PciBdf m_iioBdf {};
    /// @brief Readiness state flag.
    bool m_ready { false };
};

} // namespace ras::intel::xeon_iio_ras
