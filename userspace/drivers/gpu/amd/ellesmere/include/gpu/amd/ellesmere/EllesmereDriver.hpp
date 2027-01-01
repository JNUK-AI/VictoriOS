#pragma once

#include "gpu/amd/ellesmere/EllesmereDisplay.hpp"
#include "gpu/amd/ellesmere/EllesmereMm.hpp"
#include "gpu/amd/ellesmere/EllesmereOpenClBridge.hpp"
#include "gpu/amd/ellesmere/EllesmereVbios.hpp"
#include "victorios/hal/Pci.hpp"

#include <stddef.h>
#include <stdint.h>

namespace gpu::amd::ellesmere {

/// @brief Probe one `PCI` `BDF` slot for an `AMD` Ellesmere or Polaris `GPU`.
/// @tparam PciIo 32-bit `PCI` configuration transport satisfying `PortIo32Device`.
/// @param bus Zero-based `PCI` bus number.
/// @param device Zero-based `PCI` device slot `[0..31]`.
/// @param function Zero-based `PCI` function index `[0..7]`.
/// @param outInfo Populated descriptor on match.
/// @return True when a supported Polaris `GPU` with valid `BAR0`, `BAR2`, and `BAR5` is found.
/// @satisfies VICTORIOS-DRV-ELLESMERE-003-03
template <victorios::hal::PortIo32Device PciIo>
bool probeEllesmerePci(uint8_t bus, uint8_t device, uint8_t function, EllesmereDeviceInfo& outInfo) noexcept
{
    outInfo = EllesmereDeviceInfo {};
    if ((device >= 32U) || (function >= 8U))
        return false;
    using Pci             = victorios::hal::PciConfigSpace<PciIo>;
    const uint32_t ids    = Pci::readConfig32(bus, device, function, kPciRegVendorDevice);
    const uint16_t vendor = static_cast<uint16_t>(ids & 0xFFFFU);
    const uint16_t devId  = static_cast<uint16_t>(ids >> 16U);
    if (!isSupportedEllesmereId(vendor, devId))
        return false;
    if (!isDisplayPciClass(Pci::readConfig32(bus, device, function, kPciRegClassRev)))
        return false;
    const uint64_t bar0 = decodeGpuBar(Pci::readConfig32(bus, device, function, kPciRegBar0Low),
        Pci::readConfig32(bus, device, function, static_cast<uint8_t>(kPciRegBar0Low + 4U)), kBar0VramBytes);
    const uint64_t bar2 = decodeGpuBar(Pci::readConfig32(bus, device, function, kPciRegBar2Low),
        Pci::readConfig32(bus, device, function, static_cast<uint8_t>(kPciRegBar2Low + 4U)), kBar2DoorbellBytes);
    const uint64_t bar5 = decodeGpuBar(Pci::readConfig32(bus, device, function, kPciRegBar5), 0U, kBar5MmioBytes);
    if ((bar0 == 0ULL) || (bar2 == 0ULL) || (bar5 == 0ULL))
        return false;
    const uint32_t irqWord   = Pci::readConfig32(bus, device, function, kPciRegInterrupt);
    outInfo.bus              = bus;
    outInfo.device           = device;
    outInfo.function         = function;
    outInfo.irqLine          = static_cast<uint8_t>(irqWord & 0xFFU);
    outInfo.vendorId         = vendor;
    outInfo.deviceId         = devId;
    outInfo.bar0VramPhys     = bar0;
    outInfo.bar2DoorbellPhys = bar2;
    outInfo.bar5MmioPhys     = bar5;
    return true;
}

/// @brief Discover all `AMD` Ellesmere `GPU` devices across reachable `PCI` buses (`01:00.0`).
/// @tparam PciIo 32-bit `PCI` configuration transport satisfying `PortIo32Device`.
/// @param outInfos Destination array receiving discovered controller records.
/// @param maxCount Capacity of `outInfos`.
/// @return Number of matching controllers written.
/// @satisfies VICTORIOS-DRV-ELLESMERE-003-03
template <victorios::hal::PortIo32Device PciIo>
size_t probeAllEllesmerePci(EllesmereDeviceInfo* outInfos, size_t maxCount) noexcept
{
    if ((outInfos == nullptr) || (maxCount == 0U))
        return 0U;
    using Pci = victorios::hal::PciConfigSpace<PciIo>;
    uint8_t buses[256] {};
    const size_t busCount = Pci::discoverReachableBuses(buses, 256U);
    size_t found          = 0U;
    for (size_t b = 0U; (b < busCount) && (found < maxCount); ++b) {
        for (uint8_t dev = 0U; (dev < 32U) && (found < maxCount); ++dev) {
            EllesmereDeviceInfo info {};
            if (probeEllesmerePci<PciIo>(buses[b], dev, 0U, info))
                outInfos[found++] = info;
        }
    }
    return found;
}

/// @brief Enable `MMIO` decoding and bus mastering without clearing status bits.
/// @tparam PciIo 32-bit `PCI` configuration transport satisfying `PortIo32Device`.
/// @param info Validated descriptor from `probeEllesmerePci()`.
/// @return True when coordinates are valid and command bits are updated.
/// @satisfies VICTORIOS-DRV-ELLESMERE-003-03
template <victorios::hal::PortIo32Device PciIo> bool enableEllesmerePci(const EllesmereDeviceInfo& info) noexcept
{
    if ((info.device >= 32U) || (info.function >= 8U) || (info.bar5MmioPhys == 0ULL))
        return false;
    using Pci          = victorios::hal::PciConfigSpace<PciIo>;
    const uint32_t reg = Pci::readConfig32(info.bus, info.device, info.function, kPciRegCommandStatus);
    Pci::writeConfig32(
        info.bus, info.device, info.function, kPciRegCommandStatus, (reg & 0x0000FFFFU) | kPciCmdMemAndBusMaster);
    return true;
}

/// @brief Hardware-visible `DMA` ring, writeback fence, and `BAR2` doorbell backing for `MEC`.
/// @satisfies VICTORIOS-DRV-ELLESMERE-003-06
struct MecQueueBacking {
    /// @brief Mapped virtual pointer to `kCommandRingDwords` contiguous `DMA` dwords.
    volatile uint32_t* ringVirt { nullptr };
    /// @brief `256`-byte aligned `GPU` address of the command ring buffer.
    uint64_t ringGpuAddr { 0ULL };
    /// @brief Mapped virtual pointer to an `8`-byte writeback fence slot.
    volatile uint64_t* fenceVirt { nullptr };
    /// @brief `8`-byte aligned `GPU` address of the writeback fence slot.
    uint64_t fenceGpuAddr { 0ULL };
    /// @brief Mapped virtual base address of `BAR2` doorbells.
    uintptr_t doorbellVirt { 0U };
};

/// @brief Unified freestanding `AMD` Ellesmere RX 480 driver covering `5a` through `5e`.
/// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
/// @tparam PollLimit Maximum bounded iterations during engine soft reset.
/// @satisfies VICTORIOS-DRV-ELLESMERE-003-04
template <victorios::hal::MmioDevice Mmio, uint32_t PollLimit = kDefaultPollLimit> class EllesmereDriver final {
public:
    /// @brief Construct an unready driver instance.
    constexpr EllesmereDriver() noexcept = default;

    /// @brief Initialise `VRAM` carve-outs, rings, topology, and `MMIO` handle.
    /// @param mmioBase Mapped virtual base address of `BAR5`.
    /// @param info Validated `PCIe` aperture metadata.
    /// @param gopReserveBytes Leading `VRAM` bytes reserved for `GOP` scanout.
    /// @param ringReserveBytes `VRAM` bytes reserved for command rings and fences.
    /// @return `EllesmereStatus::Ok` on success, or a typed error code.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-04
    EllesmereStatus initialize(uintptr_t mmioBase, const EllesmereDeviceInfo& info, uint64_t gopReserveBytes,
        uint64_t ringReserveBytes) noexcept
    {
        m_ready = false;
        if ((mmioBase == 0U) || (info.bar0VramPhys == 0ULL) || (info.bar5MmioPhys == 0ULL))
            return EllesmereStatus::InvalidArgument;
        if (!m_vram.configure(kBar0VramBytes, gopReserveBytes, ringReserveBytes))
            return EllesmereStatus::OutOfMemory;
        m_mmioBase = mmioBase;
        m_gfxRing.reset();
        m_sdmaRing.reset();
        m_mecRing.reset();
        m_openCl.setTopology(info);
        m_ready = true;
        return EllesmereStatus::Ok;
    }

    /// @brief Parse and retain a validated `ATOM` `VBIOS` `ROM` summary.
    /// @param rom Untrusted firmware `ROM` byte span.
    /// @return `EllesmereStatus::Ok` or `InvalidVbios`.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-04
    EllesmereStatus loadVbios(victorios::types::Span<const uint8_t> rom) noexcept
    {
        return parseAtomBiosRom(rom, m_vbios) ? EllesmereStatus::Ok : EllesmereStatus::InvalidVbios;
    }

    /// @brief Allocate a `4 kB`-aligned `VRAM` region disjoint from `GOP` and rings.
    /// @param byteCount Requested byte length.
    /// @param outOffset Receives the allocated offset inside `BAR0`.
    /// @return `EllesmereStatus::Ok`, `NotReady`, or `OutOfMemory`.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-04
    EllesmereStatus allocateVram(uint64_t byteCount, uint64_t& outOffset) noexcept
    {
        outOffset = 0ULL;
        if (!m_ready)
            return EllesmereStatus::NotReady;
        return m_vram.allocate(byteCount, outOffset) ? EllesmereStatus::Ok : EllesmereStatus::OutOfMemory;
    }

    /// @brief Configure `DCE` 11.2 primary scanout registers safely.
    /// @param mode Validated display mode configuration.
    /// @return `EllesmereStatus::Ok`, `NotReady`, or `InvalidArgument`.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-04
    EllesmereStatus setDisplayMode(const DisplayModeConfig& mode) const noexcept
    {
        if (!m_ready)
            return EllesmereStatus::NotReady;
        return programDce11PrimarySurface<Mmio>(m_mmioBase, mode, kBar0VramBytes) ? EllesmereStatus::Ok
                                                                                  : EllesmereStatus::InvalidArgument;
    }

    /// @brief Probe the first active `DCE` 11.2 display pipe without modifying hardware.
    /// @param outState Receives the active pipe snapshot on success.
    /// @return `EllesmereStatus::Ok` when an active pipe is found, or `NotReady`.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-004-05
    EllesmereStatus probeActiveDisplayPipe(Dce11ScanoutState& outState) const noexcept
    {
        outState = Dce11ScanoutState {};
        if (!m_ready)
            return EllesmereStatus::NotReady;
        return probeActiveDce11Pipe<Mmio>(m_mmioBase, kBar0VramBytes, outState) ? EllesmereStatus::Ok
                                                                                : EllesmereStatus::NotReady;
    }

    /// @brief Flip the primary scanout surface address on one `DCE` 11.2 pipe.
    /// @param pipe Zero-based display pipe index `[0..5]`.
    /// @param vramSurfaceOffset 256-byte aligned surface offset inside `BAR0` `VRAM`.
    /// @return `EllesmereStatus::Ok`, `NotReady`, `InvalidArgument`, or `Timeout`.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-004-05
    EllesmereStatus flipDisplaySurface(uint8_t pipe, uint64_t vramSurfaceOffset) const noexcept
    {
        if (!m_ready)
            return EllesmereStatus::NotReady;
        if ((pipe >= kDceMaxPipes) || ((vramSurfaceOffset & 0xFFULL) != 0ULL) || (vramSurfaceOffset >= kBar0VramBytes))
            return EllesmereStatus::InvalidArgument;
        const uint64_t mcBase = readMcFbBase<Mmio>(m_mmioBase);
        if ((vramSurfaceOffset > (UINT64_MAX - mcBase)) || (((mcBase + vramSurfaceOffset) >> 40U) != 0ULL))
            return EllesmereStatus::InvalidArgument;
        return flipDce11PrimarySurface<Mmio, PollLimit>(m_mmioBase, pipe, vramSurfaceOffset, kBar0VramBytes)
            ? EllesmereStatus::Ok
            : EllesmereStatus::Timeout;
    }

    /// @brief Access the `GFX`, `SDMA`, or `MEC` command rings and OpenCL bridge.
    /// @return Mutable reference to the OpenCL compute submission bridge.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-04
    EllesmereOpenClBridge& openClBridge() noexcept
    {
        return m_openCl;
    }

    /// @brief Return mutable access to the `MEC` compute ring.
    /// @return Mutable reference to the `MEC` ring.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-04
    EllesmereCommandRing& mecRing() noexcept
    {
        return m_mecRing;
    }

    /// @brief Perform a bounded `SRBM_SOFT_RESET` across `GFX`, `SDMA`, and `MEC`.
    /// @return `EllesmereStatus::Ok`, `NotReady`, or `Timeout`.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-04
    EllesmereStatus softResetEngines() noexcept
    {
        if (!m_ready)
            return EllesmereStatus::NotReady;
        if (m_mecConfigured)
            Mmio::write32(m_mmioBase, kRegCpHqdActive, 0U);
        Mmio::write32(m_mmioBase, kRegSrbmSoftReset, kSrbmResetEngines);
        bool idle = false;
        for (uint32_t i = 0U; i < PollLimit; ++i) {
            if ((Mmio::read32(m_mmioBase, kRegSrbmStatus) & kSrbmResetEngines) == 0U) {
                idle = true;
                break;
            }
        }
        Mmio::write32(m_mmioBase, kRegSrbmSoftReset, 0U);
        if (!idle)
            return EllesmereStatus::Timeout;
        m_gfxRing.reset();
        m_sdmaRing.reset();
        m_mecRing.resetHardwareBinding();
        m_doorbellVirt  = 0U;
        m_mecConfigured = false;
        return EllesmereStatus::Ok;
    }

    /// @brief Bind a hardware-visible `MEC` ring and program `CP_HQD_*` registers.
    /// @param backing `DMA` ring, writeback fence, and `BAR2` doorbell mapping.
    /// @return `EllesmereStatus::Ok`, `NotReady`, or `InvalidArgument`.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-06
    EllesmereStatus configureMecQueue(const MecQueueBacking& backing) noexcept
    {
        if (!m_ready)
            return EllesmereStatus::NotReady;
        if (backing.doorbellVirt == 0U)
            return EllesmereStatus::InvalidArgument;
        if (!m_mecRing.bindHardware(backing.ringVirt, backing.ringGpuAddr, backing.fenceVirt, backing.fenceGpuAddr))
            return EllesmereStatus::InvalidArgument;
        Mmio::write32(m_mmioBase, kRegSrbmGfxCntl, 0U);
        Mmio::write32(m_mmioBase, kRegCpHqdActive, 0U);
        Mmio::write32(m_mmioBase, kRegCpHqdPqBase, static_cast<uint32_t>(backing.ringGpuAddr >> 8U));
        Mmio::write32(m_mmioBase, kRegCpHqdPqBaseHi, static_cast<uint32_t>(backing.ringGpuAddr >> 40U));
        Mmio::write32(m_mmioBase, kRegCpHqdPqRptr, 0U);
        Mmio::write32(m_mmioBase, kRegCpHqdPqWptr, 0U);
        Mmio::write32(m_mmioBase, kRegCpHqdPqControl, 5U);
        Mmio::write32(m_mmioBase, kRegCpHqdPqDoorbellControl, (kMecDoorbellDwordOffset << 2U) | 1U);
        Mmio::write32(m_mmioBase, kRegCpHqdActive, 1U);
        m_doorbellVirt  = backing.doorbellVirt;
        m_mecConfigured = true;
        return EllesmereStatus::Ok;
    }

    /// @brief Submit an OpenCL dispatch through the hardware-bound `MEC` queue and doorbell.
    /// @param desc Validated OpenCL dispatch descriptor.
    /// @param outFence Receives the allocated hardware writeback fence sequence number.
    /// @return `EllesmereStatus::Ok`, `NotReady`, or `InvalidArgument`.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-06
    EllesmereStatus submitComputeDispatch(const OpenClDispatchDesc& desc, uint64_t& outFence) noexcept
    {
        outFence = 0ULL;
        if (!m_ready || !m_mecConfigured)
            return EllesmereStatus::NotReady;
        return m_openCl.submitDispatch<Mmio>(desc, m_mecRing, m_mmioBase, m_doorbellVirt, outFence)
            ? EllesmereStatus::Ok
            : EllesmereStatus::InvalidArgument;
    }

    /// @brief Poll the hardware writeback fence until `fence` retires or `PollLimit` expires.
    /// @param fence Fence sequence number returned by `submitComputeDispatch()`.
    /// @return `EllesmereStatus::Ok`, `NotReady`, `InvalidArgument`, or `Timeout`.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-06
    EllesmereStatus waitComputeFence(uint64_t fence) noexcept
    {
        if (!m_ready || !m_mecConfigured)
            return EllesmereStatus::NotReady;
        if (fence == 0ULL)
            return EllesmereStatus::InvalidArgument;
        for (uint32_t i = 0U; i < PollLimit; ++i) {
            const uint64_t done = m_mecRing.pollHardwareFence();
            m_openCl.recordCompletedFence(done);
            if (done >= fence)
                return EllesmereStatus::Ok;
        }
        return EllesmereStatus::Timeout;
    }

    /// @brief Report whether the `MEC` hardware queue and doorbell are configured.
    /// @return True after `configureMecQueue()` succeeds.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-06
    bool isMecConfigured() const noexcept
    {
        return m_mecConfigured;
    }

    /// @brief Report whether the driver is ready for submissions.
    /// @return True after `initialize()` returns `EllesmereStatus::Ok`.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-04
    bool isReady() const noexcept
    {
        return m_ready;
    }

private:
    /// @brief Mapped virtual base address of `BAR5`.
    uintptr_t m_mmioBase { 0U };
    /// @brief Mapped virtual base address of `BAR2` doorbells.
    uintptr_t m_doorbellVirt { 0U };
    /// @brief Validated `ATOM` `VBIOS` metadata.
    AtomBiosSummary m_vbios {};
    /// @brief Disjoint `VRAM` carve-out allocator.
    VramCarveOutAllocator m_vram {};
    /// @brief Graphics command ring.
    EllesmereCommandRing m_gfxRing {};
    /// @brief System `DMA` command ring.
    EllesmereCommandRing m_sdmaRing {};
    /// @brief Compute `MEC` command ring.
    EllesmereCommandRing m_mecRing {};
    /// @brief OpenCL 1.2 compute submission bridge.
    EllesmereOpenClBridge m_openCl {};
    /// @brief True when the hardware `MEC` queue and doorbell are armed.
    bool m_mecConfigured { false };
    /// @brief Readiness state flag.
    bool m_ready { false };
};

} // namespace gpu::amd::ellesmere
