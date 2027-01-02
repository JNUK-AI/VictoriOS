#pragma once

#include "usb/generic/xhci/XhciTypes.hpp"
#include "victorios/hal/LocalApic.hpp"
#include "victorios/hal/Pci.hpp"

#include <stddef.h>
#include <stdint.h>

namespace usb::generic::xhci {

/// @brief Probe one `PCI` `BDF` slot for a `USB` `XHCI` host controller.
/// @tparam PciIo 32-bit `PCI` configuration transport satisfying `PortIo32Device`.
/// @param bus Zero-based `PCI` bus number.
/// @param device Zero-based `PCI` device slot `[0..31]`.
/// @param function Zero-based `PCI` function index `[0..7]`.
/// @param outInfo Populated descriptor on match.
/// @return True when a valid `XHCI` controller is discovered.
/// @satisfies VICTORIOS-DRV-XHCI-003-01
template <victorios::hal::PortIo32Device PciIo>
bool probeXhciPci(uint8_t bus, uint8_t device, uint8_t function, XhciDeviceInfo& outInfo) noexcept
{
    outInfo = XhciDeviceInfo {};
    if ((device >= 32U) || (function >= 8U))
        return false;
    using Pci          = victorios::hal::PciConfigSpace<PciIo>;
    const uint32_t ids = Pci::readConfig32(bus, device, function, kPciRegVendorDevice);
    if (static_cast<uint16_t>(ids & 0xFFFFU) == 0xFFFFU)
        return false;
    if (!isXhciPciClass(Pci::readConfig32(bus, device, function, kPciRegClassRev)))
        return false;
    const uint64_t bar0 = decodeXhciBar0(Pci::readConfig32(bus, device, function, kPciRegBar0Low),
        Pci::readConfig32(bus, device, function, kPciRegBar0High));
    if (bar0 == 0ULL)
        return false;
    const uint32_t irqWord = Pci::readConfig32(bus, device, function, kPciRegInterrupt);
    outInfo.bus            = bus;
    outInfo.device         = device;
    outInfo.function       = function;
    outInfo.irqLine        = static_cast<uint8_t>(irqWord & 0xFFU);
    outInfo.vendorId       = static_cast<uint16_t>(ids & 0xFFFFU);
    outInfo.deviceId       = static_cast<uint16_t>(ids >> 16U);
    outInfo.bar0Phys       = bar0;
    return true;
}

/// @brief Enable `MMIO` decoding and bus mastering without clearing status bits.
/// @tparam PciIo 32-bit `PCI` configuration transport satisfying `PortIo32Device`.
/// @param info Validated descriptor from `probeXhciPci()`.
/// @return True when coordinates are valid and command bits are updated.
/// @satisfies VICTORIOS-DRV-XHCI-003-01
template <victorios::hal::PortIo32Device PciIo> bool enableXhciPci(const XhciDeviceInfo& info) noexcept
{
    if ((info.device >= 32U) || (info.function >= 8U) || (info.bar0Phys == 0ULL))
        return false;
    using Pci          = victorios::hal::PciConfigSpace<PciIo>;
    const uint32_t reg = Pci::readConfig32(info.bus, info.device, info.function, kPciRegCommandStatus);
    Pci::writeConfig32(
        info.bus, info.device, info.function, kPciRegCommandStatus, (reg & 0x0000FFFFU) | kPciCmdMemAndBusMaster);
    return true;
}

/// @brief Freestanding generic `USB` 3.0 `XHCI` host controller driver.
/// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
/// @tparam PollLimit Maximum bounded iterations during halt and reset polling.
/// @satisfies VICTORIOS-DRV-XHCI-003-01
template <victorios::hal::MmioDevice Mmio, uint32_t PollLimit = kDefaultPollLimit> class XhciDriver final {
public:
    /// @brief Construct an uninitialised `XHCI` driver instance.
    constexpr XhciDriver() noexcept = default;

    /// @brief Halt, reset, and configure `DCBAA`, scratchpads, Command Ring, and Event Ring.
    /// @param mmioBase Mapped virtual base address of `BAR0`.
    /// @param dmaVirt Virtual base address of the contiguous `4 kB` `DMA` pool.
    /// @param dmaPhys Physical base address of `dmaVirt` (`64 B` aligned).
    /// @param scratchpad Optional scratchpad backing required when `HCSPARAMS2` count is non-zero.
    /// @return `XhciStatus::Ok` on success, or a typed error code.
    /// @satisfies VICTORIOS-DRV-XHCI-003-02
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - stores non-const dmaVirt handle
    XhciStatus initialize(uintptr_t mmioBase, uint8_t* dmaVirt, uint64_t dmaPhys,
        const XhciScratchpadPool& scratchpad = XhciScratchpadPool {}) noexcept
    {
        m_initialized = false;
        if ((mmioBase == 0U) || (dmaVirt == nullptr))
            return XhciStatus::InvalidArgument;
        const uint32_t rawCapLen = Mmio::read32(mmioBase, kCapRegCapLength);
        const uint32_t rawRtsoff = Mmio::read32(mmioBase, kCapRegRtsoff);
        const uint32_t rawDboff  = Mmio::read32(mmioBase, kCapRegDboff);
        const uint32_t hcs       = Mmio::read32(mmioBase, kCapRegHcsParams1);
        const uint32_t hcs2      = Mmio::read32(mmioBase, kCapRegHcsParams2);
        const uint32_t hcc       = Mmio::read32(mmioBase, kCapRegHccParams1);
        const uint8_t maxSlots   = decodeMaxSlots(hcs);
        if ((maxSlots == 0U) || !validateXhciMmioOffsets(rawCapLen, rawRtsoff, rawDboff, maxSlots))
            return XhciStatus::InvalidArgument;
        m_mmioBase = mmioBase;
        m_opBase   = rawCapLen & 0xFFU;
        m_rtBase   = rawRtsoff;
        m_dbBase   = rawDboff;
        if (!validateXhciDmaLayout(dmaPhys, kXhciDmaBytes, hcc))
            return XhciStatus::DmaLayoutError;
        m_scratchpadCount = decodeMaxScratchpadBuffers(hcs2);
        if (!validateScratchpadPool(scratchpad, m_scratchpadCount, hcc))
            return XhciStatus::DmaLayoutError;
        m_maxSlots = maxSlots;
        m_maxPorts = decodeMaxPorts(hcs, m_opBase);
        performBiosHandoff(hcc);
        if (!haltAndReset())
            return XhciStatus::Timeout;
        m_dmaVirt = dmaVirt;
        m_dmaPhys = dmaPhys;
        setupRings(scratchpad);
        Mmio::write32(m_mmioBase, m_opBase + kOpRegConfig, static_cast<uint32_t>(m_maxSlots));
        Mmio::write32(m_mmioBase, m_opBase + kOpRegUsbCmd, kCmdRunStop | kCmdInte);
        m_initialized = true;
        return XhciStatus::Ok;
    }

    /// @brief Enqueue one command `TRB` onto the command ring and ring doorbell `0`.
    /// @param trb Command `TRB` payload (`control` cycle bit is filled automatically).
    /// @return `XhciStatus::Ok`, `RingFull`, or an uninitialised error status.
    /// @satisfies VICTORIOS-DRV-XHCI-003-03
    XhciStatus enqueueCommand(const XhciTrb& trb) noexcept
    {
        if (!m_initialized)
            return XhciStatus::NotInitialized;
        if (m_cmdInFlight >= kMaxInFlightCmds)
            return XhciStatus::RingFull;
        auto* cmdRing               = static_cast<volatile XhciTrb*>(static_cast<void*>(m_dmaVirt + kCmdRingOffset));
        const uint32_t nextControl  = (trb.control & ~1U) | static_cast<uint32_t>(m_cmdCycle);
        cmdRing[m_cmdIdx].paramLow  = trb.paramLow;
        cmdRing[m_cmdIdx].paramHigh = trb.paramHigh;
        cmdRing[m_cmdIdx].status    = trb.status;
        cmdRing[m_cmdIdx].control   = nextControl;
        ++m_cmdIdx;
        if (m_cmdIdx >= kMaxInFlightCmds) {
            cmdRing[kMaxInFlightCmds].control = (kTrbTypeLink << 10U) | (1U << 1U) | static_cast<uint32_t>(m_cmdCycle);
            m_cmdCycle                        = static_cast<uint8_t>(static_cast<uint32_t>(m_cmdCycle) ^ 1U);
            m_cmdIdx                          = 0U;
        }
        ++m_cmdInFlight;
#if !defined(__ESBMC__) && !defined(CPROVER)
        asm volatile("" ::: "memory");
#endif
        Mmio::write32(m_mmioBase, m_dbBase, 0U);
        return XhciStatus::Ok;
    }

    /// @brief Poll one completed event `TRB` from interrupter `0`.
    /// @param outEvent Receives the completed event `TRB`.
    /// @return `XhciStatus::Ok`, `WouldBlock`, or an uninitialised error status.
    /// @satisfies VICTORIOS-DRV-XHCI-003-03
    XhciStatus pollEvent(XhciTrb& outEvent) noexcept
    {
        outEvent.paramLow  = 0U;
        outEvent.paramHigh = 0U;
        outEvent.status    = 0U;
        outEvent.control   = 0U;
        if (!m_initialized)
            return XhciStatus::NotInitialized;
        const auto* evtRing
            = static_cast<const volatile XhciTrb*>(static_cast<const void*>(m_dmaVirt + kEvtRingOffset));
        const uint32_t ctrl = evtRing[m_evtIdx].control;
        if ((ctrl & 1U) != static_cast<uint32_t>(m_evtCycle))
            return XhciStatus::WouldBlock;
        outEvent.paramLow  = evtRing[m_evtIdx].paramLow;
        outEvent.paramHigh = evtRing[m_evtIdx].paramHigh;
        outEvent.status    = evtRing[m_evtIdx].status;
        outEvent.control   = ctrl;
        if ((((ctrl >> 10U) & 0x3FU) == kTrbTypeCmdCompletion) && (m_cmdInFlight > 0U))
            --m_cmdInFlight;
        ++m_evtIdx;
        if (m_evtIdx >= kRingTrbCount) {
            m_evtIdx   = 0U;
            m_evtCycle = static_cast<uint8_t>(static_cast<uint32_t>(m_evtCycle) ^ 1U);
        }
        const uint64_t nextPhys = m_dmaPhys + kEvtRingOffset + (static_cast<uint64_t>(m_evtIdx) * sizeof(XhciTrb));
        Mmio::write32(m_mmioBase, m_rtBase + kRtRegErdpLow0, static_cast<uint32_t>(nextPhys & 0xFFFFFFFFULL) | 0x8U);
        Mmio::write32(m_mmioBase, m_rtBase + kRtRegErdpHigh0, static_cast<uint32_t>(nextPhys >> 32U));
        return XhciStatus::Ok;
    }

    /// @brief Trigger a safe reset on root hub port `portIndex` without clearing change bits.
    /// @param portIndex Zero-based port index strictly below `maxPorts()`.
    /// @return `XhciStatus::Ok`, `InvalidArgument`, or an uninitialised error status.
    /// @satisfies VICTORIOS-DRV-XHCI-003-03
    XhciStatus resetRootPort(uint8_t portIndex) const noexcept
    {
        if (!m_initialized)
            return XhciStatus::NotInitialized;
        if (portIndex >= m_maxPorts)
            return XhciStatus::InvalidArgument;
        const uint32_t off = m_opBase + kOpRegPortBase + (static_cast<uint32_t>(portIndex) * kOpPortStride);
        const uint32_t cur = Mmio::read32(m_mmioBase, off);
        Mmio::write32(m_mmioBase, off, sanitisePortscWrite(cur) | kPortscReset);
        return XhciStatus::Ok;
    }

    /// @brief Acknowledge pending event interrupt status flags.
    /// @return Captured `USBSTS` register value before clearing `EINT`.
    /// @satisfies VICTORIOS-DRV-XHCI-003-04
    uint32_t acknowledgeInterrupt() const noexcept
    {
        if (!m_initialized)
            return 0U;
        const uint32_t sts = Mmio::read32(m_mmioBase, m_opBase + kOpRegUsbSts);
        if ((sts & kStsEint) != 0U)
            Mmio::write32(m_mmioBase, m_opBase + kOpRegUsbSts, kStsEint);
        return sts;
    }

    /// @brief Report whether controller initialisation succeeded.
    /// @return True after `initialize()` returns `XhciStatus::Ok`.
    /// @satisfies VICTORIOS-DRV-XHCI-003-01
    bool isInitialized() const noexcept
    {
        return m_initialized;
    }

    /// @brief Return the bounded root port count.
    /// @return Root port count discovered from `HCSPARAMS1`.
    /// @satisfies VICTORIOS-DRV-XHCI-003-01
    uint8_t maxPorts() const noexcept
    {
        return m_maxPorts;
    }

    /// @brief Halt the controller and clear `DCBAA[0]` scratchpad linkage.
    /// @return `XhciStatus::Ok` when halted cleanly, or a timeout or uninitialised status.
    /// @satisfies VICTORIOS-DRV-XHCI-003-05
    XhciStatus shutdown() noexcept
    {
        if (!m_initialized)
            return XhciStatus::NotInitialized;
        Mmio::write32(m_mmioBase, m_opBase + kOpRegUsbCmd, 0U);
        bool halted = false;
        for (uint32_t i = 0U; i < PollLimit; ++i) {
            if ((Mmio::read32(m_mmioBase, m_opBase + kOpRegUsbSts) & kStsHalted) != 0U) {
                halted = true;
                break;
            }
        }
        if (!halted)
            return XhciStatus::Timeout;
        auto* dcbaa       = static_cast<volatile uint64_t*>(static_cast<void*>(m_dmaVirt));
        dcbaa[0]          = 0ULL;
        m_cmdInFlight     = 0U;
        m_scratchpadCount = 0U;
        m_initialized     = false;
        return XhciStatus::Ok;
    }

    /// @brief Return the number of unconsumed commands currently on the Command Ring.
    /// @return In-flight command count in `[0..kMaxInFlightCmds]`.
    /// @satisfies VICTORIOS-DRV-XHCI-003-05
    size_t commandsInFlight() const noexcept
    {
        return m_cmdInFlight;
    }

    /// @brief Return the scratchpad buffer count decoded from `HCSPARAMS2`.
    /// @return Required scratchpad buffer count.
    /// @satisfies VICTORIOS-DRV-XHCI-003-05
    uint16_t scratchpadCount() const noexcept
    {
        return m_scratchpadCount;
    }

private:
    /// @brief Byte offset of the Command Ring inside the `4 kB` `DMA` pool.
    static constexpr size_t kCmdRingOffset = usb::generic::xhci::kCmdRingOffset;
    /// @brief Byte offset of the Event Ring inside the `4 kB` `DMA` pool.
    static constexpr size_t kEvtRingOffset = 0x0600U;
    /// @brief Byte offset of the Event Ring Segment Table inside the `4 kB` `DMA` pool.
    static constexpr size_t kErstOffset = 0x0800U;

    /// @brief Release `BIOS` ownership on a discovered `USBLEGSUP` capability and clear `SMI` enables.
    /// @param off Byte offset of `USBLEGSUP` relative to `BAR0`.
    /// @param cap Initial `USBLEGSUP` dword read from `off`.
    /// @satisfies VICTORIOS-DRV-XHCI-003-04
    void releaseLegacyBiosOwnership(uint32_t off, uint32_t cap) const noexcept
    {
        constexpr uint32_t kBiosOwned = 1U << 16U;
        constexpr uint32_t kOsOwned   = 1U << 24U;
        constexpr uint32_t kMmioLimit = (PollLimit < 200000U) ? PollLimit : 200000U;
        if ((cap & kBiosOwned) != 0U) {
            Mmio::write32(m_mmioBase, off, cap | kOsOwned);
            bool released = false;
            for (uint32_t i = 0U; i < kMmioLimit; ++i) {
                if ((Mmio::read32(m_mmioBase, off) & kBiosOwned) == 0U) {
                    released = true;
                    break;
                }
            }
            if (!released)
                Mmio::write32(m_mmioBase, off, (Mmio::read32(m_mmioBase, off) & ~kBiosOwned) | kOsOwned);
        }
        const uint32_t ctl = Mmio::read32(m_mmioBase, off + 4U);
        Mmio::write32(m_mmioBase, off + 4U, (ctl & ~0x0000E011U) | 0xE0000000U);
    }

    /// @brief Walk `xECP` extended capabilities and perform bounded `USBLEGSUP` `BIOS`-to-OS handoff.
    /// @param hccParams1 Raw `HCCPARAMS1` capability register value.
    /// @satisfies VICTORIOS-DRV-XHCI-003-04
    void performBiosHandoff(uint32_t hccParams1) const noexcept
    {
        constexpr uint32_t kMaxExtCapHops = 16U;
        uint32_t off                      = ((hccParams1 >> 16U) & 0xFFFFU) * 4U;
        for (uint32_t hop = 0U; hop < kMaxExtCapHops; ++hop) {
            if ((off == 0U) || ((off & 3U) != 0U) || (off + 8U > kXhciBar0Bytes))
                return;
            const uint32_t cap = Mmio::read32(m_mmioBase, off);
            if ((cap & 0xFFU) == 1U) {
                releaseLegacyBiosOwnership(off, cap);
                return;
            }
            const uint32_t next = ((cap >> 8U) & 0xFFU) * 4U;
            if ((next == 0U) || (next > (kXhciBar0Bytes - off)))
                return;
            off += next;
        }
    }

    /// @brief Halt the controller, issue `HCRST`, and wait for `CNR` to clear.
    /// @return True when reset completes within `PollLimit` iterations.
    /// @satisfies VICTORIOS-DRV-XHCI-003-04
    bool haltAndReset() const noexcept
    {
        Mmio::write32(m_mmioBase, m_opBase + kOpRegUsbCmd, 0U);
        bool halted = false;
        for (uint32_t i = 0U; i < PollLimit; ++i) {
            if ((Mmio::read32(m_mmioBase, m_opBase + kOpRegUsbSts) & kStsHalted) != 0U) {
                halted = true;
                break;
            }
        }
        if (!halted)
            return false;
        Mmio::write32(m_mmioBase, m_opBase + kOpRegUsbCmd, kCmdHcReset);
        for (uint32_t i = 0U; i < PollLimit; ++i) {
            const uint32_t cmd = Mmio::read32(m_mmioBase, m_opBase + kOpRegUsbCmd);
            const uint32_t sts = Mmio::read32(m_mmioBase, m_opBase + kOpRegUsbSts);
            if (((cmd & kCmdHcReset) == 0U) && ((sts & kStsCnr) == 0U))
                return true;
        }
        return false;
    }

    /// @brief Zero `DMA` memory and program `DCBAAP`, scratchpads, Command Ring, and Event Ring.
    /// @param scratchpad Validated scratchpad backing pool.
    /// @satisfies VICTORIOS-DRV-XHCI-003-04
    void setupRings(const XhciScratchpadPool& scratchpad) noexcept
    {
        for (size_t i = 0U; i < kXhciDmaBytes; ++i)
            m_dmaVirt[i] = 0U;
        if (m_scratchpadCount > 0U) {
            auto* spArray = static_cast<uint64_t*>(static_cast<void*>(scratchpad.arrayVirt));
            for (uint16_t i = 0U; i < m_scratchpadCount; ++i) {
                spArray[i] = scratchpad.pagesPhys + (static_cast<uint64_t>(i) * 4096ULL);
                for (size_t b = 0U; b < 4096U; ++b)
                    scratchpad.pagesVirt[(static_cast<size_t>(i) * 4096U) + b] = 0U;
            }
            auto* dcbaa = static_cast<uint64_t*>(static_cast<void*>(m_dmaVirt));
            dcbaa[0]    = scratchpad.arrayPhys;
        }
        const uint64_t cmdPhys                = m_dmaPhys + kCmdRingOffset;
        const uint64_t evtPhys                = m_dmaPhys + kEvtRingOffset;
        const uint64_t erstPhys               = m_dmaPhys + kErstOffset;
        auto* cmdRing                         = static_cast<XhciTrb*>(static_cast<void*>(m_dmaVirt + kCmdRingOffset));
        cmdRing[kRingTrbCount - 1U].paramLow  = static_cast<uint32_t>(cmdPhys & 0xFFFFFFFFULL);
        cmdRing[kRingTrbCount - 1U].paramHigh = static_cast<uint32_t>(cmdPhys >> 32U);
        cmdRing[kRingTrbCount - 1U].control   = (kTrbTypeLink << 10U) | (1U << 1U) | 1U;

        auto* erst          = static_cast<XhciErstEntry*>(static_cast<void*>(m_dmaVirt + kErstOffset));
        erst[0].segmentBase = evtPhys;
        erst[0].segmentSize = static_cast<uint16_t>(kRingTrbCount);
        Mmio::write32(m_mmioBase, m_opBase + kOpRegDcbaapLow, static_cast<uint32_t>(m_dmaPhys & 0xFFFFFFFFULL));
        Mmio::write32(m_mmioBase, m_opBase + kOpRegDcbaapHigh, static_cast<uint32_t>(m_dmaPhys >> 32U));
        Mmio::write32(m_mmioBase, m_opBase + kOpRegCrcrLow, static_cast<uint32_t>(cmdPhys & 0xFFFFFFFFULL) | 1U);
        Mmio::write32(m_mmioBase, m_opBase + kOpRegCrcrHigh, static_cast<uint32_t>(cmdPhys >> 32U));
        Mmio::write32(m_mmioBase, m_rtBase + kRtRegErstsz0, 1U);
        Mmio::write32(m_mmioBase, m_rtBase + kRtRegErstbaLow0, static_cast<uint32_t>(erstPhys & 0xFFFFFFFFULL));
        Mmio::write32(m_mmioBase, m_rtBase + kRtRegErstbaHigh0, static_cast<uint32_t>(erstPhys >> 32U));
        Mmio::write32(m_mmioBase, m_rtBase + kRtRegErdpLow0, static_cast<uint32_t>(evtPhys & 0xFFFFFFFFULL));
        Mmio::write32(m_mmioBase, m_rtBase + kRtRegErdpHigh0, static_cast<uint32_t>(evtPhys >> 32U));
        m_cmdIdx      = 0U;
        m_evtIdx      = 0U;
        m_cmdInFlight = 0U;
        m_cmdCycle    = 1U;
        m_evtCycle    = 1U;
    }

    /// @brief Mapped virtual base address of `BAR0`.
    uintptr_t m_mmioBase { 0U };
    /// @brief Operational register base offset from `BAR0`.
    uint32_t m_opBase { 0U };
    /// @brief Runtime register base offset from `BAR0`.
    uint32_t m_rtBase { 0U };
    /// @brief Doorbell array base offset from `BAR0`.
    uint32_t m_dbBase { 0U };
    /// @brief Virtual address of the `4 kB` `DMA` pool.
    uint8_t* m_dmaVirt { nullptr };
    /// @brief Physical address of the `4 kB` `DMA` pool.
    uint64_t m_dmaPhys { 0ULL };
    /// @brief Current Command Ring write index.
    size_t m_cmdIdx { 0U };
    /// @brief Current Event Ring read index.
    size_t m_evtIdx { 0U };
    /// @brief Count of unconsumed commands awaiting completion events.
    /// @satisfies VICTORIOS-DRV-XHCI-003-05
    size_t m_cmdInFlight { 0U };
    /// @brief Scratchpad buffer count decoded from `HCSPARAMS2`.
    /// @satisfies VICTORIOS-DRV-XHCI-003-05
    uint16_t m_scratchpadCount { 0U };
    /// @brief Producer cycle state for the Command Ring.
    uint8_t m_cmdCycle { 1U };
    /// @brief Consumer cycle state for the Event Ring.
    uint8_t m_evtCycle { 1U };
    /// @brief Maximum enabled device slots.
    uint8_t m_maxSlots { 0U };
    /// @brief Bounded root port count.
    uint8_t m_maxPorts { 0U };
    /// @brief Initialisation state flag.
    bool m_initialized { false };
};

} // namespace usb::generic::xhci
