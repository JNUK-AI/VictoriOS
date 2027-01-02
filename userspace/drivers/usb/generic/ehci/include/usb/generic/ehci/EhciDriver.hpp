#pragma once

#include "usb/generic/ehci/EhciTypes.hpp"
#include "victorios/hal/LocalApic.hpp"
#include "victorios/hal/Pci.hpp"

#include <stddef.h>
#include <stdint.h>

namespace usb::generic::ehci {

/// @brief Probe one `PCI` `BDF` slot for a `USB` `EHCI` host controller.
/// @tparam PciIo 32-bit `PCI` configuration transport satisfying `PortIo32Device`.
/// @param bus Zero-based `PCI` bus number.
/// @param device Zero-based `PCI` device slot `[0..31]`.
/// @param function Zero-based `PCI` function index `[0..7]`.
/// @param outInfo Populated descriptor on match.
/// @return True when a valid `EHCI` controller is discovered.
/// @satisfies VICTORIOS-DRV-EHCI-003-01
template <victorios::hal::PortIo32Device PciIo>
bool probeEhciPci(uint8_t bus, uint8_t device, uint8_t function, EhciDeviceInfo& outInfo) noexcept
{
    outInfo = EhciDeviceInfo {};
    if ((device >= 32U) || (function >= 8U))
        return false;
    using Pci          = victorios::hal::PciConfigSpace<PciIo>;
    const uint32_t ids = Pci::readConfig32(bus, device, function, kPciRegVendorDevice);
    if (static_cast<uint16_t>(ids & 0xFFFFU) == 0xFFFFU)
        return false;
    if (!isEhciPciClass(Pci::readConfig32(bus, device, function, kPciRegClassRev)))
        return false;
    const uint64_t bar0 = decodeEhciBar0_64(Pci::readConfig32(bus, device, function, kPciRegBar0),
        Pci::readConfig32(bus, device, function, static_cast<uint8_t>(kPciRegBar0 + 4U)));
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

/// @brief Discover all `EHCI` controllers across bus `0` (including dual `00:1a.0` and `00:1d.0`).
/// @tparam PciIo 32-bit `PCI` configuration transport satisfying `PortIo32Device`.
/// @param outInfos Destination array receiving discovered records.
/// @param maxCount Capacity of `outInfos`.
/// @return Number of matching controllers written.
/// @satisfies VICTORIOS-DRV-EHCI-003-01
template <victorios::hal::PortIo32Device PciIo>
size_t probeAllEhciPci(EhciDeviceInfo* outInfos, size_t maxCount) noexcept
{
    if ((outInfos == nullptr) || (maxCount == 0U))
        return 0U;
    size_t found = 0U;
    for (uint8_t dev = 0U; (dev < 32U) && (found < maxCount); ++dev) {
        EhciDeviceInfo info {};
        if (probeEhciPci<PciIo>(0U, dev, 0U, info))
            outInfos[found++] = info;
    }
    return found;
}

/// @brief Enable `MMIO` decoding and bus mastering without clearing status bits.
/// @tparam PciIo 32-bit `PCI` configuration transport satisfying `PortIo32Device`.
/// @param info Validated descriptor from `probeEhciPci()`.
/// @return True when coordinates are valid and command bits are updated.
/// @satisfies VICTORIOS-DRV-EHCI-003-01
template <victorios::hal::PortIo32Device PciIo> bool enableEhciPci(const EhciDeviceInfo& info) noexcept
{
    if ((info.device >= 32U) || (info.function >= 8U) || (info.bar0Phys == 0ULL))
        return false;
    using Pci          = victorios::hal::PciConfigSpace<PciIo>;
    const uint32_t reg = Pci::readConfig32(info.bus, info.device, info.function, kPciRegCommandStatus);
    Pci::writeConfig32(
        info.bus, info.device, info.function, kPciRegCommandStatus, (reg & 0x0000FFFFU) | kPciCmdMemAndBusMaster);
    return true;
}

/// @brief Perform bounded `USBLEGSUP` `BIOS`-to-OS handoff via the `EECP` `PCI` capability.
/// @tparam PciIo 32-bit `PCI` configuration transport satisfying `PortIo32Device`.
/// @param info Validated controller metadata.
/// @param eecpOffset Extended capability offset extracted by `extractEhciEecpOffset()`.
/// @param pollLimit Maximum bounded reads waiting for `BIOS` release.
/// @return True when OS owns the controller cleanly.
/// @satisfies VICTORIOS-DRV-EHCI-003-04
template <victorios::hal::PortIo32Device PciIo>
bool performEhciBiosHandoff(
    const EhciDeviceInfo& info, uint8_t eecpOffset, uint32_t pollLimit = kDefaultPollLimit) noexcept
{
    if ((info.device >= 32U) || (info.function >= 8U) || (eecpOffset == 0U))
        return true;
    using Pci          = victorios::hal::PciConfigSpace<PciIo>;
    const uint32_t leg = Pci::readConfig32(info.bus, info.device, info.function, eecpOffset);
    if ((leg & kLegSupBiosOwned) == 0U)
        return true;
    Pci::writeConfig32(info.bus, info.device, info.function, eecpOffset, leg | kLegSupOsOwned);
    for (uint32_t i = 0U; i < pollLimit; ++i) {
        if ((Pci::readConfig32(info.bus, info.device, info.function, eecpOffset) & kLegSupBiosOwned) == 0U)
            return true;
    }
    return false;
}

/// @brief Freestanding generic `USB` 2.0 `EHCI` host controller driver.
/// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
/// @tparam PollLimit Maximum bounded iterations during halt, reset, and transfer polling.
/// @satisfies VICTORIOS-DRV-EHCI-003-01
template <victorios::hal::MmioDevice Mmio, uint32_t PollLimit = kDefaultPollLimit> class EhciDriver final {
public:
    /// @brief Construct an uninitialised `EHCI` driver instance.
    constexpr EhciDriver() noexcept = default;

    /// @brief Halt, reset, and configure periodic and asynchronous `EHCI` schedules.
    /// @param mmioBase Mapped virtual base address of `BAR0`.
    /// @param dmaVirt Virtual base address of the contiguous `8 kB` `DMA` pool.
    /// @param dmaPhys Physical base address of `dmaVirt` (`4 kB` aligned).
    /// @return `EhciStatus::Ok` on success, or a typed error code.
    /// @satisfies VICTORIOS-DRV-EHCI-003-02
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - stores non-const dmaVirt handle
    EhciStatus initialize(uintptr_t mmioBase, uint8_t* dmaVirt, uint64_t dmaPhys) noexcept
    {
        m_initialized = false;
        if ((mmioBase == 0U) || (dmaVirt == nullptr))
            return EhciStatus::InvalidArgument;
        m_mmioBase         = mmioBase;
        const uint32_t op  = Mmio::read32(mmioBase, kCapRegCapLength) & 0xFFU;
        const uint8_t pcnt = static_cast<uint8_t>(Mmio::read32(mmioBase, kCapRegHcsParams) & 0x0FU);
        if ((op < 0x10U) || ((op & 0x3U) != 0U)
            || ((op + kOpRegPortBase + (static_cast<uint32_t>(pcnt) * 4U)) > kEhciBar0Bytes))
            return EhciStatus::InvalidArgument;
        m_opBase           = op;
        m_portCount        = pcnt;
        const uint32_t hcc = Mmio::read32(mmioBase, kCapRegHccParams);
        if (!isValidEhciDma(dmaPhys, kEhciDmaBytes, hcc))
            return EhciStatus::DmaLayoutError;
        if (!haltAndReset())
            return EhciStatus::Timeout;
        m_dmaVirt    = dmaVirt;
        m_dmaPhys    = dmaPhys;
        m_ac64       = (hcc & kHcc64Bit) != 0U;
        m_dmaFaulted = false;
        setupSchedules(hcc);
        Mmio::write32(m_mmioBase, m_opBase + kOpRegConfigFlag, 1U);
        Mmio::write32(m_mmioBase, m_opBase + kOpRegUsbCmd, kCmdRunStop | kCmdAsyncEn | kCmdPeriodicEn);
        m_initialized = true;
        return EhciStatus::Ok;
    }

    /// @brief Release port ownership back to companion or `XHCI` controllers.
    /// @satisfies VICTORIOS-DRV-EHCI-003-04
    void releaseToCompanion() const noexcept
    {
        if (m_initialized)
            Mmio::write32(m_mmioBase, m_opBase + kOpRegConfigFlag, 0U);
    }

    /// @brief Submit one bounded `QTD` onto the asynchronous queue head and poll completion.
    /// @param ep Validated endpoint characteristics written into the `QH`.
    /// @param token `QTD` token including PID, byte count, and active bit.
    /// @param bufPhys Physical address of the transfer payload buffer.
    /// @return `EhciStatus::Ok`, `InvalidArgument`, `DmaLayoutError`, `TransferError`, or `Timeout`.
    /// @satisfies VICTORIOS-DRV-EHCI-003-03
    EhciStatus submitAsyncQtd(const EhciEndpointConfig& ep, uint32_t token, uint64_t bufPhys) noexcept
    {
        if (!m_initialized)
            return EhciStatus::NotInitialized;
        if (m_dmaFaulted)
            return EhciStatus::TransferError;
        m_lastTransferredBytes = 0U;
        uint32_t epChars       = 0U;
        uint32_t epCaps        = 0U;
        if (!encodeEhciQhEndpoint(ep, true, epChars, epCaps))
            return EhciStatus::InvalidArgument;
        if (!quiesceAsyncSchedule())
            return EhciStatus::Timeout;
        auto* qh                 = static_cast<volatile EhciQh*>(static_cast<void*>(m_dmaVirt + kAsyncQhOffset));
        auto* qtd                = static_cast<volatile EhciQtd*>(static_cast<void*>(m_dmaVirt + kAsyncQtdOffset));
        const uint32_t byteCount = (token >> 16U) & 0x7FFFU;
        uint32_t bufs[5] {};
        uint32_t exts[5] {};
        if (!populateEhciQtdBuffers(bufPhys, byteCount, m_ac64, bufs, exts))
            return EhciStatus::DmaLayoutError;
        for (size_t i = 0U; i < kEhciMaxQtdPages; ++i) {
            qtd->buffer[i]    = bufs[i];
            qtd->extBuffer[i] = exts[i];
        }
        qh->epChars     = epChars;
        qh->epCaps      = epCaps;
        qh->curQtd      = 0U;
        qh->token       = 0U;
        qtd->nextQtd    = 1U;
        qtd->altNextQtd = 1U;
        qtd->token      = token | kQtdTokenActive;
#if !defined(__ESBMC__) && !defined(CPROVER)
        asm volatile("" ::: "memory");
#endif
        qh->nextQtd = static_cast<uint32_t>((m_dmaPhys + kAsyncQtdOffset) & 0xFFFFFFFFULL);
        Mmio::write32(
            m_mmioBase, m_opBase + kOpRegUsbCmd, Mmio::read32(m_mmioBase, m_opBase + kOpRegUsbCmd) | kCmdAsyncEn);
        return pollAsyncQtd(qh, qtd, byteCount);
    }

    /// @brief Return actual bytes transferred by the last completed async `QTD`.
    /// @return Transferred byte count (`byteCount - residual`).
    /// @satisfies VICTORIOS-DRV-EHCI-003-05
    uint32_t lastTransferredBytes() const noexcept
    {
        return m_lastTransferredBytes;
    }

    /// @brief Report whether the asynchronous `DMA` pool is quiesced and safe to reuse.
    /// @return True when no unquiesced timeout or halt fault is latched.
    /// @satisfies VICTORIOS-DRV-EHCI-003-05
    bool isDmaQuiesced() const noexcept
    {
        return !m_dmaFaulted;
    }

    /// @brief Reset root port `portIndex` without clearing change status flags.
    /// @param portIndex Zero-based port index strictly below `portCount()`.
    /// @return `EhciStatus::Ok`, `InvalidArgument`, or an uninitialised error status.
    /// @satisfies VICTORIOS-DRV-EHCI-003-03
    EhciStatus resetRootPort(uint8_t portIndex) const noexcept
    {
        if (!m_initialized)
            return EhciStatus::NotInitialized;
        if (portIndex >= m_portCount)
            return EhciStatus::InvalidArgument;
        const uint32_t off = m_opBase + kOpRegPortBase + (static_cast<uint32_t>(portIndex) * 4U);
        const uint32_t cur = Mmio::read32(m_mmioBase, off);
        Mmio::write32(m_mmioBase, off, sanitiseEhciPortsc(cur) | kPortscReset);
        return EhciStatus::Ok;
    }

    /// @brief Acknowledge pending `EHCI` interrupt flags.
    /// @return Captured `USBSTS` mask before write-one-clear.
    /// @satisfies VICTORIOS-DRV-EHCI-003-04
    uint32_t acknowledgeInterrupt() const noexcept
    {
        if (!m_initialized)
            return 0U;
        const uint32_t sts  = Mmio::read32(m_mmioBase, m_opBase + kOpRegUsbSts);
        const uint32_t mask = kStsUsbInt | kStsUsbErr;
        if ((sts & mask) != 0U)
            Mmio::write32(m_mmioBase, m_opBase + kOpRegUsbSts, sts & mask);
        return sts;
    }

    /// @brief Report whether controller initialisation succeeded.
    /// @return True after `initialize()` returns `EhciStatus::Ok`.
    /// @satisfies VICTORIOS-DRV-EHCI-003-01
    bool isInitialized() const noexcept
    {
        return m_initialized;
    }

    /// @brief Return the root port count read from `HCSPARAMS`.
    /// @return Root port count in `[0..15]`.
    /// @satisfies VICTORIOS-DRV-EHCI-003-01
    uint8_t portCount() const noexcept
    {
        return m_portCount;
    }

private:
    /// @brief Byte offset of the asynchronous queue head inside the `8 kB` `DMA` pool.
    static constexpr size_t kAsyncQhOffset = 0x1000U;
    /// @brief Byte offset of the asynchronous `QTD` inside the `8 kB` `DMA` pool.
    static constexpr size_t kAsyncQtdOffset = 0x1080U;

    /// @brief Halt the controller and issue a bounded `HCRESET`.
    /// @return True when reset clears within `PollLimit`.
    /// @satisfies VICTORIOS-DRV-EHCI-003-04
    bool haltAndReset() const noexcept
    {
        constexpr uint32_t kMmioLimit = (PollLimit < 200000U) ? PollLimit : 200000U;
        Mmio::write32(m_mmioBase, m_opBase + kOpRegUsbCmd, 0U);
        bool halted = false;
        for (uint32_t i = 0U; i < kMmioLimit; ++i) {
            if ((Mmio::read32(m_mmioBase, m_opBase + kOpRegUsbSts) & kStsHalted) != 0U) {
                halted = true;
                break;
            }
        }
        if (!halted)
            return false;
        Mmio::write32(m_mmioBase, m_opBase + kOpRegUsbCmd, kCmdHcReset);
        for (uint32_t i = 0U; i < kMmioLimit; ++i) {
            if ((Mmio::read32(m_mmioBase, m_opBase + kOpRegUsbCmd) & kCmdHcReset) == 0U)
                return true;
        }
        return false;
    }

    /// @brief Zero `DMA` pool and initialise periodic list and reclaim-head `QH`.
    /// @param hccParams Raw `HCCPARAMS` register value.
    /// @satisfies VICTORIOS-DRV-EHCI-003-04
    void setupSchedules(uint32_t hccParams) noexcept
    {
        for (size_t i = 0U; i < kEhciDmaBytes; ++i)
            m_dmaVirt[i] = 0U;
        auto* frameList = static_cast<uint32_t*>(static_cast<void*>(m_dmaVirt));
        for (size_t i = 0U; i < 1024U; ++i)
            frameList[i] = 1U; // Terminate bit.
        const uint64_t qhPhys = m_dmaPhys + kAsyncQhOffset;
        auto* qh              = static_cast<EhciQh*>(static_cast<void*>(m_dmaVirt + kAsyncQhOffset));
        qh->horizLink         = static_cast<uint32_t>(qhPhys & 0xFFFFFFE0ULL) | 0x2U;
        qh->epChars           = 1U << 15U; // Head of reclamation list (`H = 1`).
        qh->nextQtd           = 1U;
        qh->altNextQtd        = 1U;
        if ((hccParams & kHcc64Bit) != 0U)
            Mmio::write32(m_mmioBase, m_opBase + kOpRegCtrlDsSeg, static_cast<uint32_t>(m_dmaPhys >> 32U));
        Mmio::write32(m_mmioBase, m_opBase + kOpRegPeriodicBase, static_cast<uint32_t>(m_dmaPhys & 0xFFFFFFFFULL));
        Mmio::write32(m_mmioBase, m_opBase + kOpRegAsyncList, static_cast<uint32_t>(qhPhys & 0xFFFFFFFFULL));
        Mmio::write32(m_mmioBase, m_opBase + kOpRegUsbIntr, kStsUsbInt | kStsUsbErr);
    }

    /// @brief Disable the async schedule and wait for `USBSTS.ASS` to clear before mutating `QH`.
    /// @return True when hardware stopped reading the async `QH`.
    /// @satisfies VICTORIOS-DRV-EHCI-003-05
    bool quiesceAsyncSchedule() noexcept
    {
        const uint32_t cmd = Mmio::read32(m_mmioBase, m_opBase + kOpRegUsbCmd);
        if ((cmd & kCmdAsyncEn) != 0U)
            Mmio::write32(m_mmioBase, m_opBase + kOpRegUsbCmd, cmd & ~kCmdAsyncEn);
        for (uint32_t i = 0U; i < PollLimit; ++i) {
            if ((Mmio::read32(m_mmioBase, m_opBase + kOpRegUsbSts) & kStsAsyncSched) == 0U)
                return true;
        }
        m_dmaFaulted = true;
        return false;
    }

    /// @brief Poll an active `QTD` for completion, error flags, or short-packet residual count.
    /// @param qh Active queue head pointer.
    /// @param qtd Active transfer descriptor pointer.
    /// @param byteCount Requested transfer length in bytes.
    /// @return `EhciStatus::Ok`, `TransferError`, or `Timeout`.
    /// @satisfies VICTORIOS-DRV-EHCI-003-05
    EhciStatus pollAsyncQtd(volatile EhciQh* qh, const volatile EhciQtd* qtd, uint32_t byteCount) noexcept
    {
        for (uint32_t i = 0U; i < PollLimit; ++i) {
            const uint32_t cur = qtd->token;
            if ((cur & kQtdTokenHalted) != 0U) {
                // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort qTD unlink cleanup
                (void)unlinkAndQuiesceAsyncQtd();
                return EhciStatus::TransferError;
            }
            if ((cur & kQtdTokenActive) == 0U) {
                if ((cur & kQtdTokenErrorMask) != 0U) {
                    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort qTD unlink cleanup
                    (void)unlinkAndQuiesceAsyncQtd();
                    return EhciStatus::TransferError;
                }
                const uint32_t residual = (cur >> 16U) & 0x7FFFU;
                m_lastTransferredBytes  = (byteCount >= residual) ? (byteCount - residual) : 0U;
                qh->nextQtd             = 1U;
                return EhciStatus::Ok;
            }
#if !defined(__ESBMC__) && !defined(CPROVER) && (defined(__x86_64__) || defined(__i386__))
            asm volatile("pause");
#endif
        }
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort qTD unlink cleanup
        (void)unlinkAndQuiesceAsyncQtd();
        return EhciStatus::Timeout;
    }

    /// @brief Unlink the active `QTD` and confirm hardware release via `IAA` or schedule stop.
    /// @return True when hardware ownership ended cleanly; false latches `m_dmaFaulted`.
    /// @satisfies VICTORIOS-DRV-EHCI-003-05
    bool unlinkAndQuiesceAsyncQtd() noexcept
    {
        constexpr uint32_t kMmioLimit = (PollLimit < 200000U) ? PollLimit : 200000U;
        auto* qh                      = static_cast<volatile EhciQh*>(static_cast<void*>(m_dmaVirt + kAsyncQhOffset));
        qh->nextQtd                   = 1U;
        qh->altNextQtd                = 1U;
#if !defined(__ESBMC__) && !defined(CPROVER)
        asm volatile("" ::: "memory");
#endif
        const uint32_t cmd = Mmio::read32(m_mmioBase, m_opBase + kOpRegUsbCmd);
        Mmio::write32(m_mmioBase, m_opBase + kOpRegUsbCmd, cmd | kCmdIaad);
        for (uint32_t i = 0U; i < kMmioLimit; ++i) {
            if ((Mmio::read32(m_mmioBase, m_opBase + kOpRegUsbSts) & kStsIaa) != 0U) {
                Mmio::write32(m_mmioBase, m_opBase + kOpRegUsbSts, kStsIaa);
                return true;
            }
        }
        Mmio::write32(m_mmioBase, m_opBase + kOpRegUsbCmd, cmd & ~kCmdAsyncEn);
        for (uint32_t i = 0U; i < kMmioLimit; ++i) {
            if ((Mmio::read32(m_mmioBase, m_opBase + kOpRegUsbSts) & kStsAsyncSched) == 0U)
                return true;
        }
        m_dmaFaulted = true;
        return false;
    }

    /// @brief Mapped virtual base address of `BAR0`.
    uintptr_t m_mmioBase { 0U };
    /// @brief Operational register base offset.
    uint32_t m_opBase { 0U };
    /// @brief Virtual address of the `8 kB` `DMA` pool.
    uint8_t* m_dmaVirt { nullptr };
    /// @brief Physical address of the `8 kB` `DMA` pool.
    uint64_t m_dmaPhys { 0ULL };
    /// @brief Root port count read from `HCSPARAMS`.
    uint8_t m_portCount { 0U };
    /// @brief True when controller advertises 64-bit addressing (`HCCPARAMS.AC64`).
    /// @satisfies VICTORIOS-DRV-EHCI-003-05
    bool m_ac64 { false };
    /// @brief True when timeout/error quiescing failed and `DMA` reuse is blocked.
    /// @satisfies VICTORIOS-DRV-EHCI-003-05
    bool m_dmaFaulted { false };
    /// @brief Actual byte count transferred by the last completed async `QTD`.
    /// @satisfies VICTORIOS-DRV-EHCI-003-05
    uint32_t m_lastTransferredBytes { 0U };
    /// @brief Initialisation state flag.
    bool m_initialized { false };
};

} // namespace usb::generic::ehci
