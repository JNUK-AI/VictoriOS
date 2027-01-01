#pragma once

#include "ras/intel/xeon_pcu_ras/XeonPcuRasTypes.hpp"
#include "victorios/hal/Pci.hpp"
#include "victorios/hal/PcieEcam.hpp"

#include <stddef.h>
#include <stdint.h>

namespace ras::intel::xeon_pcu_ras {

/// @brief Probe one uncore `PCI` `BDF` slot for a supported Broadwell-EP `PCU` function.
/// @tparam PciIo 32-bit `PCI` configuration transport satisfying `PortIo32Device`.
/// @param bus Zero-based `PCI` bus number (`0xFF`).
/// @param device Zero-based `PCI` device slot `[0..31]`.
/// @param function Zero-based `PCI` function index `[0..7]`.
/// @param outInfo Receives discovered `PCU` metadata.
/// @return True when a supported `PCU` device identifier matches.
/// @satisfies VICTORIOS-DRV-XEONPCURAS-002-01
template <victorios::hal::PortIo32Device PciIo>
bool probePcuPci(uint8_t bus, uint8_t device, uint8_t function, XeonPcuDeviceInfo& outInfo) noexcept
{
    outInfo.bus      = 0U;
    outInfo.device   = 0U;
    outInfo.function = 0U;
    outInfo.deviceId = 0U;
    if ((device >= 32U) || (function >= 8U))
        return false;
    using Pci             = victorios::hal::PciConfigSpace<PciIo>;
    const uint32_t ids    = Pci::readConfig32(bus, device, function, 0x00U);
    const uint16_t vendor = static_cast<uint16_t>(ids & 0xFFFFU);
    const uint16_t devId  = static_cast<uint16_t>(ids >> 16U);
    if (!isSupportedPcuId(vendor, devId))
        return false;
    outInfo.bus      = bus;
    outInfo.device   = device;
    outInfo.function = function;
    outInfo.deviceId = devId;
    return true;
}

/// @brief Freestanding Xeon E5 v4 `PCU` thermal, power, and reset-cause monitor.
/// @tparam Mmio 32-bit `MMIO` transport accessing the mapped uncore `ECAM` window.
/// @satisfies VICTORIOS-DRV-XEONPCURAS-002-01
template <victorios::hal::MmioDevice Mmio> class XeonPcuRasDriver final {
public:
    /// @brief Construct an unready `PCU` `RAS` driver instance.
    constexpr XeonPcuRasDriver() noexcept = default;

    /// @brief Bind the driver to an `ECAM` segment covering uncore bus `0xFF`.
    /// @param seg Parsed `MCFG` segment covering bus `0xFF`.
    /// @param ecamVirtBase Mapped virtual base address of `seg`.
    /// @param mappedBytes Mapped `ECAM` byte size (`0` defaults to full segment span).
    /// @return `PcuRasStatus::Ok` on success, or `InvalidArgument`.
    /// @satisfies VICTORIOS-DRV-XEONPCURAS-002-01
    PcuRasStatus initialize(
        const victorios::hal::McfgSegment& seg, uintptr_t ecamVirtBase, size_t mappedBytes = 0U) noexcept
    {
        m_ready = false;
        if ((ecamVirtBase == 0U) || (seg.startBus > kPcuUncoreBus) || (seg.endBus < kPcuUncoreBus))
            return PcuRasStatus::InvalidArgument;
        const size_t endBusPlus1 = static_cast<size_t>(seg.endBus) + 1U;
        const size_t segBytes    = (endBusPlus1 - static_cast<size_t>(seg.startBus)) * 0x100000U;
        m_mappedBytes            = (mappedBytes == 0U) ? segBytes : mappedBytes;
        m_seg                    = seg;
        m_ecamVirtBase           = ecamVirtBase;
        const victorios::hal::PciBdf pcu0 { seg.segmentGroup, kPcuUncoreBus, 0x1EU, 0U };
        const victorios::hal::PciBdf pcu2 { seg.segmentGroup, kPcuUncoreBus, 0x1EU, 2U };
        if (!inMappedAperture(pcu0) || !inMappedAperture(pcu2))
            return PcuRasStatus::InvalidArgument;
        m_ready = true;
        return PcuRasStatus::Ok;
    }

    /// @brief Capture `MCA_ERR_SRC_LOG` (`ff:1e.2`) plus thermal and power status (`ff:1e.0`).
    /// @param outReport Receives decoded error-source and thermal/power fault flags.
    /// @return `PcuRasStatus::Ok`, `NotReady`, or `AccessError`.
    /// @satisfies VICTORIOS-DRV-XEONPCURAS-002-02
    PcuRasStatus captureFaultReport(PcuFaultReport& outReport) const noexcept
    {
        outReport.resetCause.caterr              = false;
        outReport.resetCause.internalIerr        = false;
        outReport.resetCause.externalIerr        = false;
        outReport.resetCause.internalMcerr       = false;
        outReport.resetCause.externalMcerr       = false;
        outReport.resetCause.anyLatched          = false;
        outReport.thermalPower.thermTrip         = false;
        outReport.thermalPower.procHot           = false;
        outReport.thermalPower.vrHot             = false;
        outReport.thermalPower.packageOverTemp   = false;
        outReport.thermalPower.powerLimitClipped = false;
        outReport.rawErrSrcLog                   = 0U;
        if (!m_ready)
            return PcuRasStatus::NotReady;
        using Ecam = victorios::hal::PcieEcamSpace<Mmio>;
        const victorios::hal::PciBdf pcu0 { m_seg.segmentGroup, kPcuUncoreBus, 0x1EU, 0U };
        const victorios::hal::PciBdf pcu2 { m_seg.segmentGroup, kPcuUncoreBus, 0x1EU, 2U };
        uint32_t errSrc   = 0U;
        uint32_t thermReg = 0U;
        uint32_t pwrReg   = 0U;
        if (!Ecam::readConfig32(m_seg, m_ecamVirtBase, pcu2, kRegMcaErrSrcLog, errSrc)
            || !Ecam::readConfig32(m_seg, m_ecamVirtBase, pcu0, kRegPkgThermStatus, thermReg)
            || !Ecam::readConfig32(m_seg, m_ecamVirtBase, pcu0, kRegPkgPowerStatus, pwrReg)) {
            return PcuRasStatus::AccessError;
        }
        outReport.rawErrSrcLog = errSrc;
        decodeMcaErrSrcLog(errSrc, outReport.resetCause);
        decodeThermPowerStatus(thermReg, pwrReg, outReport.thermalPower);
        return PcuRasStatus::Ok;
    }

    /// @brief Clear sticky `MCA_ERR_SRC_LOG` bits using write-one-to-clear writes.
    /// @param mask Bitmask of sticky bits to clear.
    /// @return `PcuRasStatus::Ok`, `NotReady`, or `AccessError`.
    /// @satisfies VICTORIOS-DRV-XEONPCURAS-002-03
    PcuRasStatus clearErrSrcLog(uint32_t mask) const noexcept
    {
        if (!m_ready)
            return PcuRasStatus::NotReady;
        if (mask == 0U)
            return PcuRasStatus::Ok;
        const victorios::hal::PciBdf pcu2 { m_seg.segmentGroup, kPcuUncoreBus, 0x1EU, 2U };
        return victorios::hal::PcieEcamSpace<Mmio>::writeConfig32(m_seg, m_ecamVirtBase, pcu2, kRegMcaErrSrcLog, mask)
            ? PcuRasStatus::Ok
            : PcuRasStatus::AccessError;
    }

    /// @brief Report whether the driver is bound and ready.
    /// @return True after `initialize()` returns `PcuRasStatus::Ok`.
    /// @satisfies VICTORIOS-DRV-XEONPCURAS-002-01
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

    /// @brief Bound `MCFG` segment covering uncore bus `0xFF`.
    victorios::hal::McfgSegment m_seg {};
    /// @brief Mapped virtual base address of `ECAM`.
    uintptr_t m_ecamVirtBase { 0U };
    /// @brief Mapped byte size of the `ECAM` window.
    size_t m_mappedBytes { 0U };
    /// @brief Readiness state flag.
    bool m_ready { false };
};

} // namespace ras::intel::xeon_pcu_ras
