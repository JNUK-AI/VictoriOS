#pragma once

#include "net/intel/i210/I210Types.hpp"
#include "victorios/hal/LocalApic.hpp"
#include "victorios/hal/Pci.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace net::intel::i210 {

/// @brief Probe one `PCI` `BDF` slot for a supported Intel `I210` controller.
/// @tparam PciIo 32-bit `PCI` configuration transport satisfying `PortIo32Device`.
/// @param bus Zero-based `PCI` bus number.
/// @param device Zero-based `PCI` device slot `[0..31]`.
/// @param function Zero-based `PCI` function index `[0..7]`.
/// @param outInfo Populated descriptor on match.
/// @return True when a supported controller with valid `BAR0` is found.
/// @satisfies VICTORIOS-DRV-I210-003-01
template <victorios::hal::PortIo32Device PciIo>
bool probeI210Pci(uint8_t bus, uint8_t device, uint8_t function, I210DeviceInfo& outInfo) noexcept
{
    outInfo = I210DeviceInfo {};
    if ((device >= 32U) || (function >= 8U))
        return false;
    using Pci             = victorios::hal::PciConfigSpace<PciIo>;
    const uint32_t ids    = Pci::readConfig32(bus, device, function, kPciRegVendorDevice);
    const uint16_t vendor = static_cast<uint16_t>(ids & 0xFFFFU);
    const uint16_t devId  = static_cast<uint16_t>(ids >> 16U);
    if (!isSupportedI210Id(vendor, devId))
        return false;
    const uint32_t bar0Low = Pci::readConfig32(bus, device, function, kPciRegBar0);
    const uint32_t bar0Hi  = ((bar0Low & 0x06U) == 0x04U)
        ? Pci::readConfig32(bus, device, function, static_cast<uint8_t>(kPciRegBar0 + 4U))
        : 0U;
    const uint64_t bar0    = decodeMmioBar64(bar0Low, bar0Hi, kMinBar0Bytes);
    if (bar0 == 0ULL)
        return false;
    const uint32_t bar3Low = Pci::readConfig32(bus, device, function, kPciRegBar3);
    const uint32_t bar3Hi  = ((bar3Low & 0x06U) == 0x04U)
        ? Pci::readConfig32(bus, device, function, static_cast<uint8_t>(kPciRegBar3 + 4U))
        : 0U;
    const uint64_t bar3    = decodeMmioBar64(bar3Low, bar3Hi, kBar3MsixBytes);
    const uint32_t irqWord = Pci::readConfig32(bus, device, function, kPciRegInterrupt);
    outInfo.bus            = bus;
    outInfo.device         = device;
    outInfo.function       = function;
    outInfo.irqLine        = static_cast<uint8_t>(irqWord & 0xFFU);
    outInfo.vendorId       = vendor;
    outInfo.deviceId       = devId;
    outInfo.bar0Phys       = bar0;
    outInfo.bar3Phys       = bar3;
    return true;
}

/// @brief Discover all Intel `I210` controllers across reachable `PCI` buses.
/// @tparam PciIo 32-bit `PCI` configuration transport satisfying `PortIo32Device`.
/// @param outInfos Destination array receiving discovered controller records.
/// @param maxCount Capacity of `outInfos`.
/// @return Number of matching controllers written to `outInfos`.
/// @satisfies VICTORIOS-DRV-I210-003-01
template <victorios::hal::PortIo32Device PciIo>
size_t probeAllI210Pci(I210DeviceInfo* outInfos, size_t maxCount) noexcept
{
    if ((outInfos == nullptr) || (maxCount == 0U))
        return 0U;
    using Pci = victorios::hal::PciConfigSpace<PciIo>;
    uint8_t buses[256] {};
    const size_t busCount = Pci::discoverReachableBuses(buses, 256U);
    size_t found          = 0U;
    for (size_t b = 0U; (b < busCount) && (found < maxCount); ++b) {
        for (uint8_t dev = 0U; (dev < 32U) && (found < maxCount); ++dev) {
            const uint32_t hdr  = Pci::readConfig32(buses[b], dev, 0U, victorios::hal::kPciRegHeaderType);
            const uint8_t fnLim = static_cast<uint8_t>((((hdr >> 16U) & 0x80U) != 0U) ? 8U : 1U);
            for (uint8_t fn = 0U; (fn < fnLim) && (found < maxCount); ++fn) {
                I210DeviceInfo info {};
                if (probeI210Pci<PciIo>(buses[b], dev, fn, info))
                    outInfos[found++] = info;
            }
        }
    }
    return found;
}

/// @brief Enable `MMIO` decoding and bus mastering without clearing status bits.
/// @tparam PciIo 32-bit `PCI` configuration transport satisfying `PortIo32Device`.
/// @param info Validated controller descriptor from `probeI210Pci()`.
/// @return True when coordinates are valid and command bits are updated.
/// @satisfies VICTORIOS-DRV-I210-003-01
template <victorios::hal::PortIo32Device PciIo> bool enableI210Pci(const I210DeviceInfo& info) noexcept
{
    if ((info.device >= 32U) || (info.function >= 8U) || (info.bar0Phys == 0ULL))
        return false;
    using Pci          = victorios::hal::PciConfigSpace<PciIo>;
    const uint32_t reg = Pci::readConfig32(info.bus, info.device, info.function, kPciRegCommandStatus);
    Pci::writeConfig32(
        info.bus, info.device, info.function, kPciRegCommandStatus, (reg & 0x0000FFFFU) | kPciCmdMemAndBusMaster);
    return true;
}

/// @brief Freestanding Intel `I210` Gigabit Ethernet controller driver.
/// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
/// @tparam PollLimit Maximum bounded iterations during reset and queue enable.
/// @satisfies VICTORIOS-DRV-I210-003-01
template <victorios::hal::MmioDevice Mmio, uint32_t PollLimit = kDefaultPollLimit> class I210Driver final {
public:
    /// @brief Construct an uninitialised `I210` driver instance.
    constexpr I210Driver() noexcept = default;

    /// @brief Reset the controller, extract its `MAC`, and initialise `RX`/`TX` rings.
    /// @param mmioBase Mapped virtual base address of `BAR0`.
    /// @param dmaVirt Virtual base address of the contiguous `DMA` pool (`68 kB`).
    /// @param dmaPhys Physical base address of `dmaVirt` (`128 B` aligned).
    /// @return `I210Status::Ok` on success, or a typed error code.
    /// @satisfies VICTORIOS-DRV-I210-003-02
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - stores non-const dmaVirt handle
    I210Status initialize(uintptr_t mmioBase, uint8_t* dmaVirt, uint64_t dmaPhys) noexcept
    {
        m_initialized = false;
        if ((mmioBase == 0U) || (dmaVirt == nullptr))
            return I210Status::InvalidArgument;
        if (!isValidDmaRingLayout(dmaPhys, kTotalDmaBytes))
            return I210Status::DmaLayoutError;
        m_mmioBase = mmioBase;
        m_dmaVirt  = dmaVirt;
        m_dmaPhys  = dmaPhys;
        Mmio::write32(m_mmioBase, kRegEimc, 0xFFFFFFFFU);
        Mmio::write32(m_mmioBase, kRegImc, 0xFFFFFFFFU);
        if (!resetController())
            return I210Status::Timeout;
        startPhyAutoNeg();
        if (!readMacAddress())
            return I210Status::InvalidMac;
        setupRings();
        if (!enableQueues()) {
            disableQueuesOnFailure();
            return I210Status::Timeout;
        }
        // Re-arm RX tail after RXDCTL0.ENABLE settles on 82576/I210 silicon.
        Mmio::write32(m_mmioBase, kRegRdt0, static_cast<uint32_t>(kRingDescCount - 1U));
        m_initialized = true;
        return I210Status::Ok;
    }

    /// @brief Enqueue one Ethernet frame onto the `TX` descriptor ring.
    /// @param frame Source frame bytes (`14..1518 B`).
    /// @return `I210Status::Ok`, `WouldBlock`, or an error code.
    /// @satisfies VICTORIOS-DRV-I210-003-03
    I210Status transmitFrame(victorios::types::Span<const uint8_t> frame) noexcept
    {
        if (!m_initialized)
            return I210Status::NotInitialized;
        if ((frame.data() == nullptr) || !isValidFrameLength(frame.size()))
            return I210Status::InvalidArgument;
        auto* txRing         = static_cast<volatile I210TxDesc*>(static_cast<void*>(m_dmaVirt + kTxRingOffset));
        const uint16_t next  = static_cast<uint16_t>((static_cast<uint32_t>(m_txTail) + 1U) % kRingDescCount);
        const uint32_t ddBit = static_cast<uint32_t>(kDescStatDd);
        // Reserve one sentinel descriptor so TDT never wraps equal to TDH while full.
        if (((static_cast<uint32_t>(txRing[m_txTail].status) & ddBit) == 0U)
            || ((static_cast<uint32_t>(txRing[next].status) & ddBit) == 0U)) {
            return I210Status::WouldBlock;
        }
        uint8_t* dst = m_dmaVirt + kTxBufOffset + (static_cast<size_t>(m_txTail) * kPacketBufBytes);
        for (size_t i = 0U; i < frame.size(); ++i)
            dst[i] = frame[i];
        txRing[m_txTail].length = static_cast<uint16_t>(frame.size());
        txRing[m_txTail].cmd    = static_cast<uint8_t>(
            static_cast<uint32_t>(kTxCmdEop) | static_cast<uint32_t>(kTxCmdIfcs) | static_cast<uint32_t>(kTxCmdRs));
        txRing[m_txTail].status = 0U;
#if !defined(__ESBMC__) && !defined(CPROVER)
        asm volatile("" ::: "memory");
#endif
        m_txTail = next;
        Mmio::write32(m_mmioBase, kRegTdt0, static_cast<uint32_t>(m_txTail));
        return I210Status::Ok;
    }

    /// @brief Pop one completed Ethernet frame from the `RX` descriptor ring.
    /// @param dst Destination buffer receiving the frame.
    /// @param outLen Receives the copied frame length in bytes.
    /// @return `I210Status::Ok`, `WouldBlock`, or an error code.
    /// @satisfies VICTORIOS-DRV-I210-003-03
    I210Status receiveFrame(victorios::types::Span<uint8_t> dst, size_t& outLen) noexcept
    {
        outLen = 0U;
        if (!m_initialized)
            return I210Status::NotInitialized;
        if (dst.data() == nullptr)
            return I210Status::InvalidArgument;
        auto* rxRing = static_cast<volatile I210RxDesc*>(static_cast<void*>(m_dmaVirt));
        for (uint16_t step = 0U; step < kRingDescCount; ++step) {
            const uint32_t stsErr = rxRing[m_rxNext].statusError;
            if ((stsErr & static_cast<uint32_t>(kDescStatDd)) == 0U)
                return I210Status::WouldBlock;
            const size_t rxIdx = static_cast<size_t>(m_rxNext);
            uint8_t* src       = m_dmaVirt + kRxBufOffset + (rxIdx * kPacketBufBytes);
            const size_t len   = static_cast<size_t>(rxRing[m_rxNext].length);
            const bool isEop   = (stsErr & static_cast<uint32_t>(kDescStatEop)) != 0U;
            I210Status st      = I210Status::Ok;
            bool consumed      = false;
            if (m_discardUntilEop) {
                zeroBytes(src, kPacketBufBytes);
                if (isEop)
                    m_discardUntilEop = false;
            } else if (!isEop) {
                zeroBytes(src, kPacketBufBytes);
                m_discardUntilEop = true;
            } else if (((stsErr & kRxAdvErrMask) != 0U) || !isValidFrameLength(len) || (len > dst.size())) {
                zeroBytes(src, kPacketBufBytes);
                st       = I210Status::HardwareError;
                consumed = true;
            } else {
                for (size_t i = 0U; i < len; ++i)
                    dst[i] = src[i];
                outLen   = len;
                consumed = true;
            }
            rxRing[m_rxNext].pktAddr     = m_dmaPhys + kRxBufOffset + (static_cast<uint64_t>(rxIdx) * kPacketBufBytes);
            rxRing[m_rxNext].statusError = 0U;
            rxRing[m_rxNext].length      = 0U;
            rxRing[m_rxNext].vlan        = 0U;
#if !defined(__ESBMC__) && !defined(CPROVER)
            asm volatile("" ::: "memory");
#endif
            Mmio::write32(m_mmioBase, kRegRdt0, static_cast<uint32_t>(m_rxNext));
            m_rxNext = static_cast<uint16_t>((static_cast<uint32_t>(m_rxNext) + 1U) % kRingDescCount);
            if (consumed)
                return st;
        }
        return I210Status::WouldBlock;
    }

    /// @brief Enable or disable extended `I210` interrupt masks.
    /// @param enabled True to enable interrupts, false to mask all sources.
    /// @satisfies VICTORIOS-DRV-I210-003-04
    void setInterruptsEnabled(bool enabled) const noexcept
    {
        if (!m_initialized)
            return;
        if (enabled) {
            Mmio::write32(m_mmioBase, kRegEims, 0x80000003U);
            Mmio::write32(m_mmioBase, kRegIms, 0x00000084U);
        } else {
            Mmio::write32(m_mmioBase, kRegEimc, 0xFFFFFFFFU);
            Mmio::write32(m_mmioBase, kRegImc, 0xFFFFFFFFU);
        }
    }

    /// @brief Acknowledge pending `I210` interrupt cause flags.
    /// @return Captured `EICR` bitmask before clearing.
    /// @satisfies VICTORIOS-DRV-I210-003-04
    uint32_t acknowledgeInterrupt() const noexcept
    {
        if (!m_initialized)
            return 0U;
        const uint32_t cause = Mmio::read32(m_mmioBase, kRegEicr);
        if (cause != 0U)
            Mmio::write32(m_mmioBase, kRegEicr, cause);
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification, register read, or cleanup
        (void)Mmio::read32(m_mmioBase, kRegIcr);
        return cause;
    }

    /// @brief Report whether link status is currently up.
    /// @return True when initialised and `STATUS.LU` is asserted.
    /// @satisfies VICTORIOS-DRV-I210-003-04
    bool isLinkUp() const noexcept
    {
        return m_initialized && ((Mmio::read32(m_mmioBase, kRegStatus) & kStatusLu) != 0U);
    }

    /// @brief Report whether controller initialisation succeeded.
    /// @return True after `initialize()` returns `I210Status::Ok`.
    /// @satisfies VICTORIOS-DRV-I210-003-01
    bool isInitialized() const noexcept
    {
        return m_initialized;
    }

    /// @brief Return one byte of the extracted 6-byte hardware address.
    /// @param index Byte index in `[0..5]`.
    /// @return Hardware address byte, or zero when out of range.
    /// @satisfies VICTORIOS-DRV-I210-003-04
    uint8_t macByte(size_t index) const noexcept
    {
        return (index < 6U) ? m_mac[index] : static_cast<uint8_t>(0U);
    }

    /// @brief Return a read-only pointer to the 6-byte hardware `MAC` address.
    /// @return Pointer to the internal 6-byte address array.
    /// @satisfies VICTORIOS-DRV-I210-003-05
    const uint8_t* macAddress() const noexcept
    {
        return m_mac;
    }

private:
    /// @brief Issue a bounded software reset and assert link up.
    /// @return True when `CTRL.RST` clears within `PollLimit` reads.
    /// @satisfies VICTORIOS-DRV-I210-003-04
    bool resetController() const noexcept
    {
        const uint32_t ctrl = Mmio::read32(m_mmioBase, kRegCtrl);
        Mmio::write32(m_mmioBase, kRegCtrl, ctrl | kCtrlRst);
        for (uint32_t i = 0U; i < PollLimit; ++i) {
            if ((Mmio::read32(m_mmioBase, kRegCtrl) & kCtrlRst) == 0U) {
                Mmio::write32(m_mmioBase, kRegCtrl, (Mmio::read32(m_mmioBase, kRegCtrl) & ~kCtrlLrst) | kCtrlSlu);
                Mmio::write32(m_mmioBase, kRegCtrlExt, Mmio::read32(m_mmioBase, kRegCtrlExt) | kCtrlExtDriverInit);
                return true;
            }
        }
        return false;
    }

    /// @brief Extract and validate the 6-byte `MAC` address from `RAL0`/`RAH0`.
    /// @return True when a valid unicast address is retrieved.
    /// @satisfies VICTORIOS-DRV-I210-003-04
    bool readMacAddress() noexcept
    {
        const uint32_t ral = Mmio::read32(m_mmioBase, kRegRal0);
        const uint32_t rah = Mmio::read32(m_mmioBase, kRegRah0);
        m_mac[0]           = static_cast<uint8_t>(ral & 0xFFU);
        m_mac[1]           = static_cast<uint8_t>((ral >> 8U) & 0xFFU);
        m_mac[2]           = static_cast<uint8_t>((ral >> 16U) & 0xFFU);
        m_mac[3]           = static_cast<uint8_t>((ral >> 24U) & 0xFFU);
        m_mac[4]           = static_cast<uint8_t>(rah & 0xFFU);
        m_mac[5]           = static_cast<uint8_t>((rah >> 8U) & 0xFFU);
        if (!isValidMacAddress(m_mac))
            return false;
        Mmio::write32(m_mmioBase, kRegRah0, (rah & 0x0000FFFFU) | (1U << 31U));
        return true;
    }

    /// @brief Zero `DMA` pool and program `RX`/`TX` descriptor rings.
    /// @satisfies VICTORIOS-DRV-I210-003-04
    void setupRings() noexcept
    {
        zeroBytes(m_dmaVirt, kTotalDmaBytes);
        auto* rxRing = static_cast<I210RxDesc*>(static_cast<void*>(m_dmaVirt));
        auto* txRing = static_cast<I210TxDesc*>(static_cast<void*>(m_dmaVirt + kTxRingOffset));
        for (uint16_t i = 0U; i < kRingDescCount; ++i) {
            const uint64_t off   = static_cast<uint64_t>(i) * kPacketBufBytes;
            rxRing[i].pktAddr    = m_dmaPhys + kRxBufOffset + off;
            txRing[i].bufferAddr = m_dmaPhys + kTxBufOffset + off;
            txRing[i].status     = kDescStatDd;
        }
        Mmio::write32(m_mmioBase, kRegSrrctl0, kSrrctlAdvOneBuf2K);
        Mmio::write32(m_mmioBase, kRegRdbal0, static_cast<uint32_t>(m_dmaPhys & 0xFFFFFFFFULL));
        Mmio::write32(m_mmioBase, kRegRdbah0, static_cast<uint32_t>(m_dmaPhys >> 32U));
        Mmio::write32(m_mmioBase, kRegRdlen0, static_cast<uint32_t>(kRingDescCount * sizeof(I210RxDesc)));
        Mmio::write32(m_mmioBase, kRegRdh0, 0U);
        Mmio::write32(m_mmioBase, kRegRdt0, static_cast<uint32_t>(kRingDescCount - 1U));

        const uint64_t txPhys = m_dmaPhys + kTxRingOffset;
        Mmio::write32(m_mmioBase, kRegTdbal0, static_cast<uint32_t>(txPhys & 0xFFFFFFFFULL));
        Mmio::write32(m_mmioBase, kRegTdbah0, static_cast<uint32_t>(txPhys >> 32U));
        Mmio::write32(m_mmioBase, kRegTdlen0, static_cast<uint32_t>(kRingDescCount * sizeof(I210TxDesc)));
        Mmio::write32(m_mmioBase, kRegTdh0, 0U);
        Mmio::write32(m_mmioBase, kRegTdt0, 0U);
        m_rxNext = 0U;
        m_txTail = 0U;
    }

    /// @brief Enable `RX`/`TX` queues and wait for hardware acknowledgement.
    /// @return True when both queues report enabled within `PollLimit`.
    /// @satisfies VICTORIOS-DRV-I210-003-04
    bool enableQueues() const noexcept
    {
        Mmio::write32(m_mmioBase, kRegRctl, kRctlEn | kRctlBam | kRctlSecrc);
        Mmio::write32(m_mmioBase, kRegTctl, kTctlEn | kTctlPsp);
        Mmio::write32(m_mmioBase, kRegRxdctl0, kQueueEnable);
        Mmio::write32(m_mmioBase, kRegTxdctl0, kQueueEnable);
        for (uint32_t i = 0U; i < PollLimit; ++i) {
            const bool rxOn = (Mmio::read32(m_mmioBase, kRegRxdctl0) & kQueueEnable) != 0U;
            const bool txOn = (Mmio::read32(m_mmioBase, kRegTxdctl0) & kQueueEnable) != 0U;
            if (rxOn && txOn)
                return true;
        }
        return false;
    }

    /// @brief Restart transceiver auto-negotiation via the `MDIC` register with bounded polling.
    /// @satisfies VICTORIOS-DRV-I210-003-05
    void startPhyAutoNeg() const noexcept
    {
        Mmio::write32(m_mmioBase, kRegMdic, kMdicPhyAutonegRestart);
        for (uint32_t i = 0U; i < PollLimit; ++i) {
            if ((Mmio::read32(m_mmioBase, kRegMdic) & kMdicReady) != 0U)
                break;
        }
    }

    /// @brief Disable `RX`/`TX` engines and reset the controller after queue-enable timeout.
    /// @satisfies VICTORIOS-DRV-I210-003-05
    void disableQueuesOnFailure() const noexcept
    {
        Mmio::write32(m_mmioBase, kRegRctl, 0U);
        Mmio::write32(m_mmioBase, kRegTctl, 0U);
        Mmio::write32(m_mmioBase, kRegRxdctl0, 0U);
        Mmio::write32(m_mmioBase, kRegTxdctl0, 0U);
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification, register read, or cleanup
        (void)resetController();
    }

    /// @brief Overwrite a byte buffer with zeros.
    /// @param ptr Target buffer pointer.
    /// @param len Byte length to zero.
    /// @satisfies VICTORIOS-DRV-I210-003-04
    static void zeroBytes(uint8_t* ptr, size_t len) noexcept
    {
        for (size_t i = 0U; i < len; ++i)
            ptr[i] = 0U;
    }

    /// @brief Mapped virtual base address of `BAR0`.
    uintptr_t m_mmioBase { 0U };
    /// @brief Virtual address of the `DMA` ring and buffer pool.
    uint8_t* m_dmaVirt { nullptr };
    /// @brief Physical address of the `DMA` ring and buffer pool.
    uint64_t m_dmaPhys { 0ULL };
    /// @brief Extracted 6-byte hardware address.
    uint8_t m_mac[6] {};
    /// @brief Next `RX` descriptor index to inspect.
    uint16_t m_rxNext { 0U };
    /// @brief Next `TX` descriptor tail index to submit.
    uint16_t m_txTail { 0U };
    /// @brief True while discarding trailing fragments after an `EOP == 0` descriptor.
    bool m_discardUntilEop { false };
    /// @brief Initialisation state flag.
    bool m_initialized { false };
};

} // namespace net::intel::i210
