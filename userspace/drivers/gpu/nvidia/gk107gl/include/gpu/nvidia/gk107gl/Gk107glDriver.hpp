#pragma once

#include "gpu/nvidia/gk107gl/Gk107glDisplay.hpp"
#include "gpu/nvidia/gk107gl/Gk107glFifo.hpp"
#include "gpu/nvidia/gk107gl/Gk107glMm.hpp"
#include "gpu/nvidia/gk107gl/Gk107glOpenClBridge.hpp"
#include "gpu/nvidia/gk107gl/Gk107glVbios.hpp"
#include "victorios/hal/Pci.hpp"

#include <stddef.h>
#include <stdint.h>

namespace gpu::nvidia::gk107gl {

/// @brief Probe one `PCI` `BDF` slot for an `NVIDIA` `GK107GL` `GRID` `K1` `GPU`.
/// @tparam PciIo 32-bit `PCI` configuration transport satisfying `PortIo32Device`.
/// @param bus Zero-based `PCI` bus number.
/// @param device Zero-based `PCI` device slot `[0..31]`.
/// @param function Zero-based `PCI` function index `[0..7]`.
/// @param outInfo Populated descriptor on match.
/// @return True when a supported `GK107GL` `GPU` with valid `BAR0`, `BAR1`, and `BAR3` is found.
/// @satisfies VICTORIOS-DRV-GK107GL-003-03
template <victorios::hal::PortIo32Device PciIo>
bool probeGk107glPci(uint8_t bus, uint8_t device, uint8_t function, Gk107glDeviceInfo& outInfo) noexcept
{
    outInfo.bus            = 0U;
    outInfo.device         = 0U;
    outInfo.function       = 0U;
    outInfo.irqLine        = 0U;
    outInfo.vendorId       = 0U;
    outInfo.deviceId       = 0U;
    outInfo.subsysVendorId = 0U;
    outInfo.subsysDeviceId = 0U;
    outInfo.bar0MmioPhys   = 0ULL;
    outInfo.bar1VramPhys   = 0ULL;
    outInfo.bar3InstPhys   = 0ULL;
    if ((device >= 32U) || (function >= 8U))
        return false;
    using Pci             = victorios::hal::PciConfigSpace<PciIo>;
    const uint32_t ids    = Pci::readConfig32(bus, device, function, kPciRegVendorDevice);
    const uint16_t vendor = static_cast<uint16_t>(ids & 0xFFFFU);
    const uint16_t devId  = static_cast<uint16_t>(ids >> 16U);
    if (!isSupportedGk107glId(vendor, devId))
        return false;
    if (!isNvidiaGpuPciClass(Pci::readConfig32(bus, device, function, kPciRegClassRev)))
        return false;
    const uint64_t bar0 = decodeNvidiaBar(Pci::readConfig32(bus, device, function, kPciRegBar0), 0U, kBar0MmioBytes);
    const uint64_t bar1 = decodeNvidiaBar(Pci::readConfig32(bus, device, function, kPciRegBar1Low),
        Pci::readConfig32(bus, device, function, static_cast<uint8_t>(kPciRegBar1Low + 4U)), kBar1VramBytes);
    const uint64_t bar3 = decodeNvidiaBar(Pci::readConfig32(bus, device, function, kPciRegBar3Low),
        Pci::readConfig32(bus, device, function, static_cast<uint8_t>(kPciRegBar3Low + 4U)), kBar3InstBytes);
    if ((bar0 == 0ULL) || (bar1 == 0ULL) || (bar3 == 0ULL))
        return false;
    const uint32_t subsys  = Pci::readConfig32(bus, device, function, kPciRegSubsys);
    const uint32_t irqWord = Pci::readConfig32(bus, device, function, kPciRegInterrupt);
    outInfo.bus            = bus;
    outInfo.device         = device;
    outInfo.function       = function;
    outInfo.irqLine        = static_cast<uint8_t>(irqWord & 0xFFU);
    outInfo.vendorId       = vendor;
    outInfo.deviceId       = devId;
    outInfo.subsysVendorId = static_cast<uint16_t>(subsys & 0xFFFFU);
    outInfo.subsysDeviceId = static_cast<uint16_t>(subsys >> 16U);
    outInfo.bar0MmioPhys   = bar0;
    outInfo.bar1VramPhys   = bar1;
    outInfo.bar3InstPhys   = bar3;
    return true;
}

/// @brief Discover all `GK107GL` `GPU` functions across reachable `PCI` buses (`05`–`08`).
/// @tparam PciIo 32-bit `PCI` configuration transport satisfying `PortIo32Device`.
/// @param outInfos Destination array receiving discovered controller records.
/// @param maxCount Capacity of `outInfos`.
/// @return Number of matching controllers written.
/// @satisfies VICTORIOS-DRV-GK107GL-003-03
template <victorios::hal::PortIo32Device PciIo>
size_t probeAllGk107glPci(Gk107glDeviceInfo* outInfos, size_t maxCount) noexcept
{
    if ((outInfos == nullptr) || (maxCount == 0U))
        return 0U;
    using Pci = victorios::hal::PciConfigSpace<PciIo>;
    uint8_t buses[256] {};
    const size_t busCount = Pci::discoverReachableBuses(buses, 256U);
    size_t found          = 0U;
    for (size_t b = 0U; (b < busCount) && (found < maxCount); ++b) {
        for (uint8_t dev = 0U; (dev < 32U) && (found < maxCount); ++dev) {
            Gk107glDeviceInfo info {};
            if (probeGk107glPci<PciIo>(buses[b], dev, 0U, info))
                outInfos[found++] = info;
        }
    }
    return found;
}

/// @brief Enable `MMIO` decoding and bus mastering without clearing read/write-one-to-clear status bits.
/// @tparam PciIo 32-bit `PCI` configuration transport satisfying `PortIo32Device`.
/// @param info Validated descriptor from `probeGk107glPci()`.
/// @return True when coordinates are valid and command bits are updated.
/// @satisfies VICTORIOS-DRV-GK107GL-003-03
template <victorios::hal::PortIo32Device PciIo> bool enableGk107glPci(const Gk107glDeviceInfo& info) noexcept
{
    if ((info.device >= 32U) || (info.function >= 8U) || (info.bar0MmioPhys == 0ULL))
        return false;
    using Pci          = victorios::hal::PciConfigSpace<PciIo>;
    const uint32_t reg = Pci::readConfig32(info.bus, info.device, info.function, kPciRegCommandStatus);
    Pci::writeConfig32(
        info.bus, info.device, info.function, kPciRegCommandStatus, (reg & 0x0000FFFFU) | kPciCmdMemAndBusMaster);
    return true;
}

/// @brief Unified freestanding `NVIDIA` `GK107GL` `GRID` `K1` driver.
/// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
/// @tparam PollLimit Maximum bounded iterations during `PMC` engine reset or waits.
/// @satisfies VICTORIOS-DRV-GK107GL-003-04
template <victorios::hal::MmioDevice Mmio, uint32_t PollLimit = kDefaultPollLimit> class Gk107glDriver final {
public:
    /// @brief Construct an unready driver instance.
    constexpr Gk107glDriver() noexcept = default;

    /// @brief Verify `GK107` silicon, configure `VRAM` carve-outs, and reset rings.
    /// @param mmioBase Mapped virtual base address of `BAR0`.
    /// @param info Validated `PCI` aperture metadata.
    /// @param gopReserveBytes Leading `VRAM` bytes reserved for `GOP` scanout.
    /// @param channelReserveBytes `VRAM` bytes reserved for channels and fences.
    /// @return `Gk107glStatus::Ok` on success, or a typed error code.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-04
    Gk107glStatus initialize(uintptr_t mmioBase, const Gk107glDeviceInfo& info, uint64_t gopReserveBytes,
        uint64_t channelReserveBytes) noexcept
    {
        m_ready = false;
        if ((mmioBase == 0U) || (info.bar0MmioPhys == 0ULL) || (info.bar1VramPhys == 0ULL))
            return Gk107glStatus::InvalidArgument;
        const uint32_t boot0 = Mmio::read32(mmioBase, kRegPmcBoot0);
        if (!isGk107Boot0(boot0))
            return Gk107glStatus::HardwareMismatch;
        if (!m_vram.configure(kBar1VramBytes, gopReserveBytes, channelReserveBytes))
            return Gk107glStatus::OutOfMemory;
        m_mmioBase = mmioBase;
        m_computeRing.reset();
        m_copyRing.reset();
        m_openCl.setTopology(info);
        m_ready = true;
        return Gk107glStatus::Ok;
    }

    /// @brief Parse and retain a validated `NVIDIA` `BIT` `VBIOS` `ROM` summary.
    /// @param rom Untrusted firmware `ROM` byte span.
    /// @return `Gk107glStatus::Ok` or `InvalidVbios`.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-04
    Gk107glStatus loadVbios(victorios::types::Span<const uint8_t> rom) noexcept
    {
        return parseNvidiaVbiosRom(rom, m_vbios) ? Gk107glStatus::Ok : Gk107glStatus::InvalidVbios;
    }

    /// @brief Allocate a `4 kB`-aligned `VRAM` region disjoint from `GOP` and channels.
    /// @param byteCount Requested byte length.
    /// @param outOffset Receives the allocated offset inside `BAR1`.
    /// @return `Gk107glStatus::Ok`, `NotReady`, or `OutOfMemory`.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-04
    Gk107glStatus allocateVram(uint64_t byteCount, uint64_t& outOffset) noexcept
    {
        outOffset = 0ULL;
        if (!m_ready)
            return Gk107glStatus::NotReady;
        return m_vram.allocate(byteCount, outOffset) ? Gk107glStatus::Ok : Gk107glStatus::OutOfMemory;
    }

    /// @brief Configure `PDISP` head 0 primary scanout registers safely.
    /// @param mode Validated display mode configuration.
    /// @return `Gk107glStatus::Ok`, `NotReady`, or `InvalidArgument`.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-04
    Gk107glStatus setDisplayMode(const DisplayModeConfig& mode) const noexcept
    {
        if (!m_ready)
            return Gk107glStatus::NotReady;
        return programPdispHead0Surface<Mmio>(m_mmioBase, mode, kBar1VramBytes) ? Gk107glStatus::Ok
                                                                                : Gk107glStatus::InvalidArgument;
    }

    /// @brief Read the current `GK107` die temperature from `NV_PTHERM_TEMP` in `°C`.
    /// @param outCelsius Receives the decoded die temperature in degrees Celsius.
    /// @return `Gk107glStatus::Ok` or `NotReady`.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-04
    Gk107glStatus readDieTemperatureCelsius(uint32_t& outCelsius) const noexcept
    {
        outCelsius = 0U;
        if (!m_ready)
            return Gk107glStatus::NotReady;
        outCelsius = Mmio::read32(m_mmioBase, kRegPthermTemp) & 0x1FFU;
        return Gk107glStatus::Ok;
    }

    /// @brief Access the OpenCL compute submission bridge.
    /// @return Mutable reference to the bridge instance.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-04
    Gk107glOpenClBridge& openClBridge() noexcept
    {
        return m_openCl;
    }

    /// @brief Return mutable access to the compute pushbuffer ring.
    /// @return Mutable reference to the compute ring.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-04
    Gk107glPushRing& computeRing() noexcept
    {
        return m_computeRing;
    }

    /// @brief Perform a bounded `PMC` engine reset across `PFIFO`, `PGRAPH`, and `CE`.
    /// @return `Gk107glStatus::Ok`, `NotReady`, or `Timeout`.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-04
    Gk107glStatus softResetEngines() noexcept
    {
        if (!m_ready)
            return Gk107glStatus::NotReady;
        const uint32_t saved = Mmio::read32(m_mmioBase, kRegPmcEnable);
        Mmio::write32(m_mmioBase, kRegPmcEnable, saved & ~kPmcEnableEnginesMask);
        Mmio::write32(m_mmioBase, kRegPmcEnable, saved | kPmcEnableEnginesMask);
        bool idle = false;
        for (uint32_t i = 0U; i < PollLimit; ++i) {
            if ((Mmio::read32(m_mmioBase, kRegPfifoEngRunlistBase) & kPfifoEngRunlistPendingBit) == 0U) {
                idle = true;
                break;
            }
        }
        if (!idle)
            return Gk107glStatus::Timeout;
        m_computeRing.resetHardwareBinding();
        m_copyRing.reset();
        m_userdVirt         = 0U;
        m_channelConfigured = false;
        return Gk107glStatus::Ok;
    }

    /// @brief Bind hardware-visible compute channel `DMA` rings and `USERD` doorbell page.
    /// @param backing `DMA` pushbuffer, `GPFIFO`, semaphore, and `USERD` backing.
    /// @return `Gk107glStatus::Ok`, `NotReady`, or `InvalidArgument`.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-06
    Gk107glStatus configureComputeChannel(const ChannelRingBacking& backing) noexcept
    {
        if (!m_ready)
            return Gk107glStatus::NotReady;
        if (backing.userdVirt == 0U)
            return Gk107glStatus::InvalidArgument;
        if (!m_computeRing.bindHardware(backing))
            return Gk107glStatus::InvalidArgument;
        Mmio::write32(backing.userdVirt, kRegUserdGpGetOffset, 0U);
        Mmio::write32(backing.userdVirt, kRegUserdGpPutOffset, 0U);
        m_userdVirt         = backing.userdVirt;
        m_channelConfigured = true;
        return Gk107glStatus::Ok;
    }

    /// @brief Populate `PDE`/`RAMIN`/`RAMFC`, commit the `PFIFO` runlist, and bind `DMA` rings.
    /// @param spec Disjoint `VRAM` and `GPU` address layout for the hardware channel.
    /// @param backing `DMA` pushbuffer, `GPFIFO`, semaphore, and `USERD` backing.
    /// @return `Gk107glStatus::Ok`, `NotReady`, `InvalidArgument`, or `Timeout`.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-06
    Gk107glStatus bindHardwareFifoChannel(
        const KeplerChannelSetupSpec& spec, const ChannelRingBacking& backing) noexcept
    {
        if (!m_ready)
            return Gk107glStatus::NotReady;
        if ((backing.userdVirt == 0U) || !Gk107glPushRing::isValidBacking(backing))
            return Gk107glStatus::InvalidArgument;
        const Gk107glStatus st = setupKeplerChannelAndRunlist<Mmio, PollLimit>(m_mmioBase, spec);
        if (st != Gk107glStatus::Ok)
            return st;
        const Gk107glStatus cfg = configureComputeChannel(backing);
        if (cfg != Gk107glStatus::Ok)
            Mmio::write32(m_mmioBase, kRegPfifoChanCtrlBase + (spec.channelId * 8U), 0U);
        return cfg;
    }

    /// @brief Submit an OpenCL dispatch through the bound compute channel and `USERD`.
    /// @param desc Validated OpenCL dispatch descriptor.
    /// @param outFence Receives the allocated hardware semaphore fence sequence number.
    /// @return `Gk107glStatus::Ok`, `NotReady`, or `InvalidArgument`.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-06
    Gk107glStatus submitComputeDispatch(const OpenClDispatchDesc& desc, uint64_t& outFence) noexcept
    {
        outFence = 0ULL;
        if (!m_ready || !m_channelConfigured)
            return Gk107glStatus::NotReady;
        return m_openCl.submitDispatch<Mmio>(desc, m_computeRing, m_userdVirt, outFence)
            ? Gk107glStatus::Ok
            : Gk107glStatus::InvalidArgument;
    }

    /// @brief Poll the hardware semaphore slot until `fence` retires or `PollLimit` expires.
    /// @param fence Fence sequence number returned by `submitComputeDispatch()`.
    /// @return `Gk107glStatus::Ok`, `NotReady`, `InvalidArgument`, or `Timeout`.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-06
    Gk107glStatus waitComputeFence(uint64_t fence) noexcept
    {
        if (!m_ready || !m_channelConfigured)
            return Gk107glStatus::NotReady;
        if (fence == 0ULL)
            return Gk107glStatus::InvalidArgument;
        for (uint32_t i = 0U; i < PollLimit; ++i) {
            const uint64_t done = m_computeRing.pollHardwareFence();
            m_openCl.recordCompletedFence(done);
            if (done >= fence)
                return Gk107glStatus::Ok;
        }
        return Gk107glStatus::Timeout;
    }

    /// @brief Report whether the compute channel `DMA` rings and `USERD` are configured.
    /// @return True after `configureComputeChannel()` succeeds.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-06
    [[nodiscard]] bool isChannelConfigured() const noexcept
    {
        return m_channelConfigured;
    }

    /// @brief Report whether the driver is ready for submissions.
    /// @return True after `initialize()` returns `Gk107glStatus::Ok`.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-06
    [[nodiscard]] bool isReady() const noexcept
    {
        return m_ready;
    }

private:
    /// @brief Mapped virtual base address of `BAR0`.
    uintptr_t m_mmioBase { 0U };
    /// @brief Mapped virtual base address of the channel `USERD` page.
    uintptr_t m_userdVirt { 0U };
    /// @brief Validated `NVIDIA` `BIT` `VBIOS` metadata.
    NvidiaVbiosSummary m_vbios {};
    /// @brief Disjoint `VRAM` carve-out allocator.
    VramCarveOutAllocator m_vram {};
    /// @brief Compute pushbuffer and `GPFIFO` ring.
    Gk107glPushRing m_computeRing {};
    /// @brief `DMA` copy pushbuffer ring.
    Gk107glPushRing m_copyRing {};
    /// @brief OpenCL 1.2 compute submission bridge.
    Gk107glOpenClBridge m_openCl {};
    /// @brief True when the hardware compute channel and `USERD` are armed.
    bool m_channelConfigured { false };
    /// @brief Readiness state flag.
    bool m_ready { false };
};

} // namespace gpu::nvidia::gk107gl
