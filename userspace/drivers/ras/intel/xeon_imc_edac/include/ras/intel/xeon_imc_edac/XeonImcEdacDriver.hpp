#pragma once

#include "ras/intel/xeon_imc_edac/XeonImcEdacTypes.hpp"
#include "victorios/hal/Pci.hpp"
#include "victorios/hal/PcieEcam.hpp"

#include <stddef.h>
#include <stdint.h>

namespace ras::intel::xeon_imc_edac {

/// @brief Probe one uncore `PCI` `BDF` slot for a supported `IMC` error function.
/// @tparam PciIo 32-bit `PCI` configuration transport satisfying `PortIo32Device`.
/// @param bus Zero-based `PCI` bus number (`0xFF`).
/// @param device Zero-based `PCI` device slot `[0..31]`.
/// @param function Zero-based `PCI` function index `[0..7]`.
/// @param outInfo Receives discovered channel metadata.
/// @return True when a supported `IMC` device identifier matches.
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-002-01
template <victorios::hal::PortIo32Device PciIo>
bool probeImcChannelPci(uint8_t bus, uint8_t device, uint8_t function, ImcChannelInfo& outInfo) noexcept
{
    outInfo.mc       = 0U;
    outInfo.channel  = 0U;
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
    if (!isSupportedImcId(vendor, devId))
        return false;
    const bool isMc1 = (devId == kMc1Ch0ErrDeviceId) || (devId == kMc1Ch1ErrDeviceId) || (devId == kMc1TaDeviceId);
    outInfo.mc       = static_cast<uint8_t>(isMc1 ? 1U : 0U);
    outInfo.channel  = static_cast<uint8_t>((function == 3U) ? 1U : 0U);
    outInfo.bus      = bus;
    outInfo.device   = device;
    outInfo.function = function;
    outInfo.deviceId = devId;
    return true;
}

/// @brief Freestanding Xeon E5 v4 `IMC` `EDAC` and `DIMM` thermal monitor.
/// @tparam Mmio 32-bit `MMIO` transport accessing the mapped uncore `ECAM` window.
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-002-01
template <victorios::hal::MmioDevice Mmio> class XeonImcEdacDriver final {
public:
    /// @brief Construct an unready `IMC` `EDAC` driver instance.
    constexpr XeonImcEdacDriver() noexcept = default;

    /// @brief Bind the driver to an `ECAM` segment covering uncore bus `0xFF`.
    /// @param seg Parsed `MCFG` segment covering bus `0xFF`.
    /// @param ecamVirtBase Mapped virtual base address of `seg`.
    /// @param mappedBytes Mapped `ECAM` byte size (`0` defaults to full segment span).
    /// @return `ImcEdacStatus::Ok` on success, or `InvalidArgument`.
    /// @satisfies VICTORIOS-DRV-XEONIMCEDAC-002-01
    ImcEdacStatus initialize(
        const victorios::hal::McfgSegment& seg, uintptr_t ecamVirtBase, size_t mappedBytes = 0U) noexcept
    {
        m_ready = false;
        if ((ecamVirtBase == 0U) || (seg.startBus > kImcUncoreBus) || (seg.endBus < kImcUncoreBus))
            return ImcEdacStatus::InvalidArgument;
        const size_t endBusPlus1 = static_cast<size_t>(seg.endBus) + 1U;
        const size_t segBytes    = (endBusPlus1 - static_cast<size_t>(seg.startBus)) * 0x100000U;
        m_mappedBytes            = (mappedBytes == 0U) ? segBytes : mappedBytes;
        m_seg                    = seg;
        m_ecamVirtBase           = ecamVirtBase;
        m_ready                  = true;
        return ImcEdacStatus::Ok;
    }

    /// @brief Read `ECC` corrected counts and `DIMM` thermal status for one channel.
    /// @param ch Validated `IMC` channel metadata.
    /// @param outReport Receives decoded error counts and thermal alarms.
    /// @return `ImcEdacStatus::Ok`, `InvalidArgument`, `NotReady`, or `AccessError`.
    /// @satisfies VICTORIOS-DRV-XEONIMCEDAC-002-02
    ImcEdacStatus readChannelReport(const ImcChannelInfo& ch, ImcFaultReport& outReport) const noexcept
    {
        outReport.mc             = 0U;
        outReport.channel        = 0U;
        outReport.evenCorrErrors = 0U;
        outReport.oddCorrErrors  = 0U;
        outReport.overflow       = false;
        outReport.tempCelsius    = 0U;
        outReport.overTemp       = false;
        outReport.throttled      = false;
        if (!m_ready)
            return ImcEdacStatus::NotReady;
        if ((ch.device >= 32U) || (ch.function >= 8U) || (ch.mc >= kMaxMemoryControllers))
            return ImcEdacStatus::InvalidArgument;
        using Ecam = victorios::hal::PcieEcamSpace<Mmio>;
        const victorios::hal::PciBdf bdf { m_seg.segmentGroup, ch.bus, ch.device, ch.function };
        if (!inMappedAperture(bdf))
            return ImcEdacStatus::AccessError;
        uint32_t errReg  = 0U;
        uint32_t tempReg = 0U;
        if (!Ecam::readConfig32(m_seg, m_ecamVirtBase, bdf, kRegCorrErrCnt0, errReg)
            || !Ecam::readConfig32(m_seg, m_ecamVirtBase, bdf, kRegDimmTempStat, tempReg)) {
            return ImcEdacStatus::AccessError;
        }
        outReport.mc      = ch.mc;
        outReport.channel = ch.channel;
        decodeCorrErrCnt(errReg, outReport.evenCorrErrors, outReport.oddCorrErrors, outReport.overflow);
        decodeDimmTempStatus(tempReg, outReport.tempCelsius, outReport.overTemp, outReport.throttled);
        return ImcEdacStatus::Ok;
    }

    /// @brief Clear latched corrected `ECC` error counters and overflow bits for one channel.
    /// @param ch Validated `IMC` channel metadata.
    /// @return `ImcEdacStatus::Ok`, `InvalidArgument`, `NotReady`, or `AccessError`.
    /// @satisfies VICTORIOS-DRV-XEONIMCEDAC-002-03
    ImcEdacStatus clearChannelCounters(const ImcChannelInfo& ch) const noexcept
    {
        if (!m_ready)
            return ImcEdacStatus::NotReady;
        if ((ch.device >= 32U) || (ch.function >= 8U) || (ch.mc >= kMaxMemoryControllers))
            return ImcEdacStatus::InvalidArgument;
        const victorios::hal::PciBdf bdf { m_seg.segmentGroup, ch.bus, ch.device, ch.function };
        if (!inMappedAperture(bdf))
            return ImcEdacStatus::AccessError;
        return victorios::hal::PcieEcamSpace<Mmio>::writeConfig32(
                   m_seg, m_ecamVirtBase, bdf, kRegCorrErrCnt0, kCorrErrCntClearMask)
            ? ImcEdacStatus::Ok
            : ImcEdacStatus::AccessError;
    }

    /// @brief Report whether the driver is bound and ready.
    /// @return True after `initialize()` returns `ImcEdacStatus::Ok`.
    /// @satisfies VICTORIOS-DRV-XEONIMCEDAC-002-01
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

} // namespace ras::intel::xeon_imc_edac
