#pragma once

#include "audio/generic/hda/HdaTypes.hpp"
#include "victorios/hal/LocalApic.hpp"
#include "victorios/hal/Pci.hpp"

#include <stddef.h>
#include <stdint.h>

namespace audio::generic::hda {

/// @brief Probe one `PCI` `BDF` slot for an `HDA` controller.
/// @tparam PciIo 32-bit `PCI` configuration transport satisfying `PortIo32Device`.
/// @param bus Zero-based `PCI` bus number.
/// @param device Zero-based `PCI` device slot `[0..31]`.
/// @param function Zero-based `PCI` function index `[0..7]`.
/// @param outInfo Populated descriptor on match.
/// @return True when a valid `HDA` controller is discovered.
/// @satisfies VICTORIOS-DRV-HDA-003-01
template <victorios::hal::PortIo32Device PciIo>
bool probeHdaPci(uint8_t bus, uint8_t device, uint8_t function, HdaDeviceInfo& outInfo) noexcept
{
    outInfo = HdaDeviceInfo {};
    if ((device >= 32U) || (function >= 8U))
        return false;
    using Pci          = victorios::hal::PciConfigSpace<PciIo>;
    const uint32_t ids = Pci::readConfig32(bus, device, function, kPciRegVendorDevice);
    if (static_cast<uint16_t>(ids & 0xFFFFU) == 0xFFFFU)
        return false;
    if (!isHdaPciClass(Pci::readConfig32(bus, device, function, kPciRegClassRev)))
        return false;
    const uint64_t bar0 = decodeHdaBar0(Pci::readConfig32(bus, device, function, kPciRegBar0Low),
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

/// @brief Discover all `HDA` controllers across reachable `PCI` buses (`00:1b.0`, `01:00.1`).
/// @tparam PciIo 32-bit `PCI` configuration transport satisfying `PortIo32Device`.
/// @param outInfos Destination array receiving discovered controller records.
/// @param maxCount Capacity of `outInfos`.
/// @return Number of matching controllers written.
/// @satisfies VICTORIOS-DRV-HDA-003-01
template <victorios::hal::PortIo32Device PciIo> size_t probeAllHdaPci(HdaDeviceInfo* outInfos, size_t maxCount) noexcept
{
    if ((outInfos == nullptr) || (maxCount == 0U))
        return 0U;
    using Pci = victorios::hal::PciConfigSpace<PciIo>;
    uint8_t buses[256] {};
    const size_t busCount = Pci::discoverReachableBuses(buses, 256U);
    size_t found          = 0U;
    for (size_t b = 0U; (b < busCount) && (found < maxCount); ++b) {
        for (uint8_t dev = 0U; (dev < 32U) && (found < maxCount); ++dev) {
            const uint32_t id0 = Pci::readConfig32(buses[b], dev, 0U, kPciRegVendorDevice);
            if (static_cast<uint16_t>(id0 & 0xFFFFU) == 0xFFFFU)
                continue;
            const uint32_t hdr  = Pci::readConfig32(buses[b], dev, 0U, victorios::hal::kPciRegHeaderType);
            const uint8_t maxFn = static_cast<uint8_t>((((hdr >> 16U) & 0x80U) != 0U) ? 8U : 1U);
            for (uint8_t fn = 0U; (fn < maxFn) && (found < maxCount); ++fn) {
                HdaDeviceInfo info {};
                if (probeHdaPci<PciIo>(buses[b], dev, fn, info))
                    outInfos[found++] = info;
            }
        }
    }
    return found;
}

/// @brief Enable `MMIO` decoding and bus mastering without clearing status bits.
/// @tparam PciIo 32-bit `PCI` configuration transport satisfying `PortIo32Device`.
/// @param info Validated descriptor from `probeHdaPci()`.
/// @return True when coordinates are valid and command bits are updated.
/// @satisfies VICTORIOS-DRV-HDA-003-01
template <victorios::hal::PortIo32Device PciIo> bool enableHdaPci(const HdaDeviceInfo& info) noexcept
{
    if ((info.device >= 32U) || (info.function >= 8U) || (info.bar0Phys == 0ULL))
        return false;
    using Pci          = victorios::hal::PciConfigSpace<PciIo>;
    const uint32_t reg = Pci::readConfig32(info.bus, info.device, info.function, kPciRegCommandStatus);
    Pci::writeConfig32(
        info.bus, info.device, info.function, kPciRegCommandStatus, (reg & 0x0000FFFFU) | kPciCmdMemAndBusMaster);
    return true;
}

/// @brief Freestanding shared Intel and `AMD` `HDA` controller driver.
/// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
/// @tparam PollLimit Maximum bounded iterations during reset and verb polling.
/// @satisfies VICTORIOS-DRV-HDA-003-01
template <victorios::hal::MmioDevice Mmio, uint32_t PollLimit = kDefaultPollLimit> class HdaDriver final {
public:
    /// @brief Construct an uninitialised `HDA` driver instance.
    constexpr HdaDriver() noexcept = default;

    /// @brief Reset the controller, discover codecs, and initialise `CORB` and `RIRB`.
    /// @param mmioBase Mapped virtual base address of `BAR0`.
    /// @param dmaVirt Virtual base address of the contiguous `8 kB` `DMA` pool.
    /// @param dmaPhys Physical base address of `dmaVirt` (`128 B` aligned).
    /// @return `HdaStatus::Ok` on success, or a typed error code.
    /// @satisfies VICTORIOS-DRV-HDA-003-02
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - stores non-const dmaVirt handle
    HdaStatus initialize(uintptr_t mmioBase, uint8_t* dmaVirt, uint64_t dmaPhys) noexcept
    {
        m_initialized         = false;
        m_outputStreamRunning = false;
        if ((mmioBase == 0U) || (dmaVirt == nullptr))
            return HdaStatus::InvalidArgument;
        m_mmioBase          = mmioBase;
        const uint32_t gcap = static_cast<uint32_t>(readMmio16(mmioBase, kRegGcap));
        if (!validateHdaDmaLayout(dmaPhys, kHdaDmaBytes, gcap))
            return HdaStatus::DmaLayoutError;
        writeMmio8(mmioBase, kRegRirbSts, kRirbStsClearMask);
        if (!resetController())
            return HdaStatus::Timeout;
        m_inputStreams  = static_cast<uint8_t>((gcap >> 8U) & 0x0FU);
        m_outputStreams = static_cast<uint8_t>((gcap >> 12U) & 0x0FU);
        m_codecMask     = static_cast<uint16_t>(readMmio16(mmioBase, kRegStateSts) & 0x7FFFU);
        m_dmaVirt       = dmaVirt;
        m_dmaPhys       = dmaPhys;
        setupCommandRings();
        m_initialized = true;
        return HdaStatus::Ok;
    }

    /// @brief Send one codec verb via `CORB` and wait for its correlated `RIRB` response.
    /// @param codecAddr Target codec address (`0..14`).
    /// @param nodeId Target audio function node (`0..127`).
    /// @param payload20 Twenty-bit verb and parameter payload.
    /// @param outResponse Receives the matching solicited 64-bit `RIRB` response entry.
    /// @return `HdaStatus::Ok`, `InvalidArgument`, `Timeout`, or an uninitialised error status.
    /// @satisfies VICTORIOS-DRV-HDA-003-03
    HdaStatus sendVerb(uint8_t codecAddr, uint8_t nodeId, uint32_t payload20, uint64_t& outResponse) noexcept
    {
        outResponse = 0ULL;
        if (!m_initialized)
            return HdaStatus::NotInitialized;
        uint32_t verb = 0U;
        if (!encodeCodecVerb(codecAddr, nodeId, payload20, verb))
            return HdaStatus::InvalidArgument;
        drainPendingRirb();
        const uint16_t corbRp = static_cast<uint16_t>(readMmio16(m_mmioBase, kRegCorbRp) & 0xFFU);
        const uint16_t nextWp = static_cast<uint16_t>((static_cast<uint32_t>(m_corbWp) + 1U) & 0xFFU);
        if (nextWp == corbRp)
            return HdaStatus::Timeout;
        auto* corb     = static_cast<volatile uint32_t*>(static_cast<void*>(m_dmaVirt));
        m_corbWp       = nextWp;
        corb[m_corbWp] = verb;
#if !defined(__ESBMC__) && !defined(CPROVER)
        asm volatile("" ::: "memory");
#endif
        writeMmio16(m_mmioBase, kRegCorbWp, m_corbWp);
        const auto* rirb = static_cast<const volatile uint64_t*>(static_cast<const void*>(m_dmaVirt + kRirbOffset));
        for (uint32_t i = 0U; i < PollLimit; ++i) {
            const uint16_t wp = static_cast<uint16_t>(readMmio16(m_mmioBase, kRegRirbWp) & 0xFFU);
            for (uint32_t step = 0U; (step < 256U) && (m_rirbRp != wp); ++step) {
                m_rirbRp             = static_cast<uint16_t>((static_cast<uint32_t>(m_rirbRp) + 1U) & 0xFFU);
                const uint64_t entry = rirb[m_rirbRp];
                if (isUnsolicitedRirbEntry(entry)) {
                    pushUnsolicited(entry);
                } else if (isMatchingSolicitedResponse(entry, codecAddr)) {
                    writeMmio8(m_mmioBase, kRegRirbSts, kRirbStsClearMask);
                    outResponse = entry;
                    return HdaStatus::Ok;
                } else {
                    // Discard non-matching solicited responses from other codecs.
                }
            }
        }
        return HdaStatus::Timeout;
    }

    /// @brief Pop one queued unsolicited `RIRB` event when available.
    /// @param outEvent Receives the oldest buffered unsolicited `64`-bit entry.
    /// @return True when an event was popped, false when the queue is empty.
    /// @satisfies VICTORIOS-DRV-HDA-003-05
    bool popUnsolicitedEvent(uint64_t& outEvent) noexcept
    {
        outEvent = 0ULL;
        if (m_unsolCount == 0U)
            return false;
        outEvent    = m_unsolQueue[m_unsolHead];
        m_unsolHead = static_cast<uint8_t>((static_cast<uint32_t>(m_unsolHead) + 1U) % kUnsolQueueDepth);
        --m_unsolCount;
        return true;
    }

    /// @brief Configure the first output stream descriptor with a `BDL` and format.
    /// @param bdlPhys Physical address of the `BDL` (`128 B` aligned).
    /// @param bufferBytes Total cyclic byte length across all `BDL` entries.
    /// @param lastValidIndex Zero-based index of the last valid `BDL` entry (`1..255`).
    /// @param format Encoded stream format word from `encodePcmFormat()`.
    /// @return `HdaStatus::Ok`, `InvalidArgument`, or an uninitialised error status.
    /// @satisfies VICTORIOS-DRV-HDA-003-03
    HdaStatus configureOutputStream(
        uint64_t bdlPhys, uint32_t bufferBytes, uint8_t lastValidIndex, uint16_t format) noexcept
    {
        if (!m_initialized)
            return HdaStatus::NotInitialized;
        if ((m_outputStreams == 0U) || ((bdlPhys & 0x7FULL) != 0ULL) || (bufferBytes == 0U) || (lastValidIndex == 0U))
            return HdaStatus::InvalidArgument;
        const uint32_t base = kRegStreamBase + (static_cast<uint32_t>(m_inputStreams) * kStreamStride);
        Mmio::write32(m_mmioBase, base + 0x00U, 1U << 20U); // STRM = 1 (non-zero stream tag)
        m_outputStreamRunning = false;
        Mmio::write32(m_mmioBase, base + 0x08U, bufferBytes);
        writeMmio16(m_mmioBase, base + 0x0CU, static_cast<uint16_t>(lastValidIndex));
        writeMmio16(m_mmioBase, base + 0x12U, format);
        Mmio::write32(m_mmioBase, base + 0x18U, static_cast<uint32_t>(bdlPhys & 0xFFFFFFFFULL));
        Mmio::write32(m_mmioBase, base + 0x1CU, static_cast<uint32_t>(bdlPhys >> 32U));
        return HdaStatus::Ok;
    }

    /// @brief Start or stop the first output stream engine, skipping redundant `MMIO` writes.
    /// @param running True to start output `DMA`, false to halt it.
    /// @satisfies VICTORIOS-DRV-HDA-003-03
    void setOutputStreamRunning(bool running) noexcept
    {
        if (!m_initialized || (m_outputStreams == 0U) || (m_outputStreamRunning == running))
            return;
        const uint32_t base = kRegStreamBase + (static_cast<uint32_t>(m_inputStreams) * kStreamStride);
        const uint32_t ctl  = Mmio::read32(m_mmioBase, base + 0x00U) & 0x00FFFFFFU;
        Mmio::write32(m_mmioBase, base + 0x00U, running ? (ctl | kSdCtlRun) : (ctl & ~kSdCtlRun));
        m_outputStreamRunning = running;
    }

    /// @brief Report whether the output stream engine is cached as running.
    /// @return True after `setOutputStreamRunning(true)` until stopped or reconfigured.
    /// @satisfies VICTORIOS-DRV-HDA-003-03
    bool isOutputStreamRunning() const noexcept
    {
        return m_outputStreamRunning;
    }

    /// @brief Acknowledge pending interrupt status flags without writing read-only `INTSTS`.
    /// @return Captured `INTSTS` register value.
    /// @satisfies VICTORIOS-DRV-HDA-003-04
    uint32_t acknowledgeInterrupt() const noexcept
    {
        if (!m_initialized)
            return 0U;
        const uint32_t sts = Mmio::read32(m_mmioBase, kRegIntSts);
        if ((sts & (1U << 30U)) != 0U)
            writeMmio8(m_mmioBase, kRegRirbSts, kRirbStsClearMask);
        for (uint8_t s = 0U; s < m_outputStreams; ++s) {
            const uint32_t bit = 1U << (static_cast<uint32_t>(m_inputStreams) + static_cast<uint32_t>(s));
            if ((sts & bit) != 0U) {
                const uint32_t base = kRegStreamBase
                    + ((static_cast<uint32_t>(m_inputStreams) + static_cast<uint32_t>(s)) * kStreamStride);
                const uint32_t ctl = Mmio::read32(m_mmioBase, base);
                Mmio::write32(m_mmioBase, base, (ctl & 0x00FFFFFFU) | (0x1CU << 24U));
            }
        }
        return sts;
    }

    /// @brief Report whether controller initialisation succeeded.
    /// @return True after `initialize()` returns `HdaStatus::Ok`.
    /// @satisfies VICTORIOS-DRV-HDA-003-01
    bool isInitialized() const noexcept
    {
        return m_initialized;
    }

    /// @brief Return the discovered codec presence bitmask from `STATESTS`.
    /// @return Fifteen-bit codec presence mask.
    /// @satisfies VICTORIOS-DRV-HDA-003-01
    uint16_t codecMask() const noexcept
    {
        return m_codecMask;
    }

private:
    /// @brief Byte offset of the `RIRB` ring inside the `8 kB` `DMA` pool.
    static constexpr size_t kRirbOffset = 0x0400U;

    /// @brief Assert and deassert `GCTL.CRST` within `PollLimit` reads.
    /// @return True when reset completes cleanly.
    /// @satisfies VICTORIOS-DRV-HDA-003-04
    bool resetController() const noexcept
    {
        Mmio::write32(m_mmioBase, kRegGctl, 0U);
        bool down = false;
        for (uint32_t i = 0U; i < PollLimit; ++i) {
            if ((Mmio::read32(m_mmioBase, kRegGctl) & kGctlCrst) == 0U) {
                down = true;
                break;
            }
        }
        if (!down)
            return false;
        Mmio::write32(m_mmioBase, kRegGctl, kGctlCrst);
        for (uint32_t i = 0U; i < PollLimit; ++i) {
            if ((Mmio::read32(m_mmioBase, kRegGctl) & kGctlCrst) != 0U)
                return true;
        }
        return false;
    }

    /// @brief Return a mask preserving read/write-one-to-clear status bits during aligned writes.
    /// @param alignedOff Four-byte aligned `MMIO` register offset.
    /// @return Bitmask clearing `R/W1C` byte lanes before merging sub-dword fields.
    /// @satisfies VICTORIOS-DRV-HDA-003-04
    static constexpr uint32_t rw1cPreserveMask(uint32_t alignedOff) noexcept
    {
        if (alignedOff == 0x0CU)
            return ~0xFFFF0000U;
        if ((alignedOff == 0x4CU) || (alignedOff == 0x5CU))
            return ~0x0000FF00U;
        if ((alignedOff >= kRegStreamBase) && (((alignedOff - kRegStreamBase) % kStreamStride) == 0U))
            return ~0xFF000000U;
        return 0xFFFFFFFFU;
    }

    /// @brief Read one 16-bit `HDA` register natively or via an aligned `MMIO` read.
    /// @param mmioBase Mapped virtual base address of `BAR0`.
    /// @param byteOff Two-byte aligned register byte offset.
    /// @return Extracted 16-bit register value.
    /// @satisfies VICTORIOS-DRV-HDA-003-04
    static uint16_t readMmio16(uintptr_t mmioBase, uint32_t byteOff) noexcept
    {
        if constexpr (requires { Mmio::read16(mmioBase, byteOff); }) {
            return Mmio::read16(mmioBase, byteOff);
        } else {
            const uint32_t aligned = byteOff & ~0x3U;
            const uint32_t shift   = (byteOff & 0x2U) * 8U;
            return static_cast<uint16_t>((Mmio::read32(mmioBase, aligned) >> shift) & 0xFFFFU);
        }
    }

    /// @brief Write one 16-bit `HDA` register natively or via an aligned read-modify-write.
    /// @param mmioBase Mapped virtual base address of `BAR0`.
    /// @param byteOff Two-byte aligned register byte offset.
    /// @param value Sixteen-bit register value to store.
    /// @satisfies VICTORIOS-DRV-HDA-003-04
    static void writeMmio16(uintptr_t mmioBase, uint32_t byteOff, uint16_t value) noexcept
    {
        if constexpr (requires { Mmio::write16(mmioBase, byteOff, value); }) {
            Mmio::write16(mmioBase, byteOff, value);
        } else {
            const uint32_t aligned = byteOff & ~0x3U;
            const uint32_t shift   = (byteOff & 0x2U) * 8U;
            const uint32_t lane    = 0xFFFFU << shift;
            const uint32_t cur     = Mmio::read32(mmioBase, aligned) & rw1cPreserveMask(aligned);
            Mmio::write32(mmioBase, aligned, (cur & ~lane) | (static_cast<uint32_t>(value) << shift));
        }
    }

    /// @brief Write one 8-bit `HDA` register natively or via an aligned read-modify-write.
    /// @param mmioBase Mapped virtual base address of `BAR0`.
    /// @param byteOff Register byte offset within `BAR0`.
    /// @param value Eight-bit register value to store.
    /// @satisfies VICTORIOS-DRV-HDA-003-04
    static void writeMmio8(uintptr_t mmioBase, uint32_t byteOff, uint8_t value) noexcept
    {
        if constexpr (requires { Mmio::write8(mmioBase, byteOff, value); }) {
            Mmio::write8(mmioBase, byteOff, value);
        } else {
            const uint32_t aligned = byteOff & ~0x3U;
            const uint32_t shift   = (byteOff & 0x3U) * 8U;
            const uint32_t lane    = 0xFFU << shift;
            const uint32_t cur     = Mmio::read32(mmioBase, aligned) & rw1cPreserveMask(aligned);
            Mmio::write32(mmioBase, aligned, (cur & ~lane) | (static_cast<uint32_t>(value) << shift));
        }
    }

    /// @brief Zero `DMA` memory and enable `CORB` and `RIRB` rings.
    /// @satisfies VICTORIOS-DRV-HDA-003-04
    void setupCommandRings() noexcept
    {
        for (size_t i = 0U; i < kHdaDmaBytes; ++i)
            m_dmaVirt[i] = 0U;
        const uint64_t rirbPhys = m_dmaPhys + kRirbOffset;
        writeMmio8(m_mmioBase, kRegCorbCtl, 0U);
        writeMmio8(m_mmioBase, kRegRirbCtl, 0U);
        Mmio::write32(m_mmioBase, kRegCorbLbase, static_cast<uint32_t>(m_dmaPhys & 0xFFFFFFFFULL));
        Mmio::write32(m_mmioBase, kRegCorbUbase, static_cast<uint32_t>(m_dmaPhys >> 32U));
        writeMmio8(m_mmioBase, kRegCorbSize, 0x02U); // 256 entries.
        writeMmio16(m_mmioBase, kRegCorbWp, 0U);
        writeMmio16(m_mmioBase, kRegCorbRp, static_cast<uint16_t>(kCorbRpReset));
        for (uint32_t i = 0U; i < PollLimit; ++i) {
            if ((readMmio16(m_mmioBase, kRegCorbRp) & kCorbRpReset) != 0U)
                break;
        }
        writeMmio16(m_mmioBase, kRegCorbRp, 0U);
        for (uint32_t i = 0U; i < PollLimit; ++i) {
            if ((readMmio16(m_mmioBase, kRegCorbRp) & kCorbRpReset) == 0U)
                break;
        }
        Mmio::write32(m_mmioBase, kRegRirbLbase, static_cast<uint32_t>(rirbPhys & 0xFFFFFFFFULL));
        Mmio::write32(m_mmioBase, kRegRirbUbase, static_cast<uint32_t>(rirbPhys >> 32U));
        writeMmio8(m_mmioBase, kRegRirbSize, 0x02U); // 256 entries.
        writeMmio16(m_mmioBase, kRegRirbWp, 0x8000U);
        writeMmio16(m_mmioBase, kRegRintCnt, 1U);
        writeMmio8(m_mmioBase, kRegRirbSts, kRirbStsClearMask);
        writeMmio8(m_mmioBase, kRegCorbCtl, static_cast<uint8_t>(kRingCtlRun));
        writeMmio8(m_mmioBase, kRegRirbCtl, static_cast<uint8_t>(kRingCtlRun | 0x01U));
        m_corbWp     = 0U;
        m_rirbRp     = 0U;
        m_unsolHead  = 0U;
        m_unsolCount = 0U;
    }

    /// @brief Append one unsolicited `RIRB` entry into the bounded ring buffer.
    /// @param entry Raw `64`-bit unsolicited `RIRB` entry.
    /// @satisfies VICTORIOS-DRV-HDA-003-05
    void pushUnsolicited(uint64_t entry) noexcept
    {
        if (m_unsolCount >= kUnsolQueueDepth)
            return;
        const size_t tail  = (static_cast<size_t>(m_unsolHead) + static_cast<size_t>(m_unsolCount)) % kUnsolQueueDepth;
        m_unsolQueue[tail] = entry;
        ++m_unsolCount;
    }

    /// @brief Drain stale `RIRB` entries before issuing a new verb, keeping unsolicited events.
    /// @satisfies VICTORIOS-DRV-HDA-003-05
    void drainPendingRirb() noexcept
    {
        writeMmio8(m_mmioBase, kRegRirbSts, kRirbStsClearMask);
        const uint16_t wp = static_cast<uint16_t>(readMmio16(m_mmioBase, kRegRirbWp) & 0xFFU);
        const auto* rirb  = static_cast<const volatile uint64_t*>(static_cast<const void*>(m_dmaVirt + kRirbOffset));
        for (uint32_t step = 0U; (step < 256U) && (m_rirbRp != wp); ++step) {
            m_rirbRp             = static_cast<uint16_t>((static_cast<uint32_t>(m_rirbRp) + 1U) & 0xFFU);
            const uint64_t entry = rirb[m_rirbRp];
            if (isUnsolicitedRirbEntry(entry))
                pushUnsolicited(entry);
        }
    }

    /// @brief Mapped virtual base address of `BAR0`.
    uintptr_t m_mmioBase { 0U };
    /// @brief Virtual base address of the `8 kB` `DMA` pool.
    uint8_t* m_dmaVirt { nullptr };
    /// @brief Physical base address of the `8 kB` `DMA` pool.
    uint64_t m_dmaPhys { 0ULL };
    /// @brief Bounded queue holding unsolicited codec events.
    /// @satisfies VICTORIOS-DRV-HDA-003-05
    uint64_t m_unsolQueue[kUnsolQueueDepth] {};
    /// @brief Discovered codec presence bitmask.
    uint16_t m_codecMask { 0U };
    /// @brief Current `CORB` write pointer.
    uint16_t m_corbWp { 0U };
    /// @brief Last consumed `RIRB` read pointer.
    uint16_t m_rirbRp { 0U };
    /// @brief Head index of `m_unsolQueue`.
    /// @satisfies VICTORIOS-DRV-HDA-003-05
    uint8_t m_unsolHead { 0U };
    /// @brief Occupied entry count in `m_unsolQueue`.
    /// @satisfies VICTORIOS-DRV-HDA-003-05
    uint8_t m_unsolCount { 0U };
    /// @brief Number of input stream descriptors.
    uint8_t m_inputStreams { 0U };
    /// @brief Number of output stream descriptors.
    uint8_t m_outputStreams { 0U };
    /// @brief Cached output stream `RUN` state preventing redundant `SD0CTL` `MMIO` accesses.
    bool m_outputStreamRunning { false };
    /// @brief Initialisation state flag.
    bool m_initialized { false };
};

} // namespace audio::generic::hda
