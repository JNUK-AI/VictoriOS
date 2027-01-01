#pragma once

#include "storage/intel/c610_ahci/C610AhciTypes.hpp"
#include "victorios/hal/AhciBlock.hpp"
#include "victorios/hal/LocalApic.hpp"
#include "victorios/hal/Pci.hpp"

#include <stddef.h>
#include <stdint.h>

namespace storage::intel::c610_ahci {

/// @brief Probe one `PCI` `BDF` slot for a supported Intel C610/X99 or ICH9 `AHCI` controller.
/// @tparam PciIo 32-bit `PCI` configuration transport satisfying `PortIo32Device`.
/// @param bus Zero-based `PCI` bus number.
/// @param device Zero-based `PCI` device slot `[0..31]`.
/// @param function Zero-based `PCI` function index `[0..7]`.
/// @param outInfo Populated device descriptor when probing succeeds.
/// @return True when a supported `AHCI` controller with valid `ABAR` is found.
/// @satisfies VICTORIOS-DRV-C610AHCI-003-01
template <victorios::hal::PortIo32Device PciIo>
bool probeC610AhciPci(uint8_t bus, uint8_t device, uint8_t function, C610AhciDeviceInfo& outInfo) noexcept
{
    outInfo = C610AhciDeviceInfo {};
    if ((device >= 32U) || (function >= 8U))
        return false;
    using Pci             = victorios::hal::PciConfigSpace<PciIo>;
    const uint32_t ids    = Pci::readConfig32(bus, device, function, kPciRegVendorDevice);
    const uint16_t vendor = static_cast<uint16_t>(ids & 0xFFFFU);
    const uint16_t devId  = static_cast<uint16_t>(ids >> 16U);
    if (!isSupportedAhciId(vendor, devId))
        return false;
    const uint32_t classRev = Pci::readConfig32(bus, device, function, kPciRegClassRev);
    if (((classRev >> 8U) & 0x00FFFFFFU) != kPciClassSataAhci)
        return false;
    const uint32_t abar = decodeAbarBar5(Pci::readConfig32(bus, device, function, kPciRegBar5));
    if (abar == 0U)
        return false;
    const uint32_t irqWord = Pci::readConfig32(bus, device, function, kPciRegInterrupt);
    outInfo.bus            = bus;
    outInfo.device         = device;
    outInfo.function       = function;
    outInfo.irqLine        = static_cast<uint8_t>(irqWord & 0xFFU);
    outInfo.vendorId       = vendor;
    outInfo.deviceId       = devId;
    outInfo.abarPhys       = static_cast<uint64_t>(abar);
    outInfo.apertureBytes  = (devId == kC610SsataDeviceId) ? kMinAbarBytes : kStdAbarBytes;
    return true;
}

/// @brief Enable `MMIO` decoding and bus-master `DMA` without clearing `PCI` status flags.
/// @tparam PciIo 32-bit `PCI` configuration transport satisfying `PortIo32Device`.
/// @param info Validated controller metadata returned by `probeC610AhciPci()`.
/// @return True when coordinates are valid and command bits are updated.
/// @satisfies VICTORIOS-DRV-C610AHCI-003-01
template <victorios::hal::PortIo32Device PciIo> bool enableC610AhciPci(const C610AhciDeviceInfo& info) noexcept
{
    if ((info.device >= 32U) || (info.function >= 8U) || (info.abarPhys == 0ULL))
        return false;
    using Pci          = victorios::hal::PciConfigSpace<PciIo>;
    const uint32_t reg = Pci::readConfig32(info.bus, info.device, info.function, kPciRegCommandStatus);
    Pci::writeConfig32(
        info.bus, info.device, info.function, kPciRegCommandStatus, enableAhciCommandBits(reg & 0x0000FFFFU));
    return true;
}

/// @brief Freestanding Intel C610/X99 and ICH9 `AHCI` controller driver.
/// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
/// @tparam PollLimit Maximum bounded iterations during handoff and polling.
/// @satisfies VICTORIOS-DRV-C610AHCI-003-01
template <victorios::hal::MmioDevice Mmio, uint32_t PollLimit = kDefaultPollLimit> class C610AhciDriver final {
public:
    /// @brief Construct an uninitialised driver instance.
    constexpr C610AhciDriver() noexcept = default;

    /// @brief Execute `BIOS`/OS handoff, validate aperture and `DMA`, and start the active port.
    /// @param mmioBase Mapped virtual base address of `ABAR` (`BAR5`).
    /// @param apertureBytes Mapped byte length (`2 kB` for sSATA or `4 kB` standard).
    /// @param dmaVirt Virtual base address of the contiguous `DMA` buffer pool.
    /// @param dmaPhys Physical base address of `dmaVirt`.
    /// @param portIndex Preferred port index (`0..maxPorts-1`).
    /// @return `AhciStatus::Ok` on success, or a typed error code.
    /// @satisfies VICTORIOS-DRV-C610AHCI-003-02
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - forwards non-const dmaVirt handle
    AhciStatus initialize(
        uintptr_t mmioBase, uint32_t apertureBytes, uint8_t* dmaVirt, uint64_t dmaPhys, uint8_t portIndex) noexcept
    {
        m_initialized   = false;
        m_apertureBytes = apertureBytes;
        m_mmioBase      = mmioBase;
        if ((mmioBase == 0U) || (dmaVirt == nullptr) || (portIndex >= maxPortsForAperture(apertureBytes)))
            return AhciStatus::InvalidArgument;
        const uint32_t cap = Mmio::read32(mmioBase, kRegCap);
        const uint64_t len = static_cast<uint64_t>(victorios::hal::kAhciDmaPages) * 4096ULL;
        if (!isDmaRangeValid(dmaPhys, len, cap))
            return AhciStatus::DmaRangeError;
        const AhciStatus hoStatus = performBiosHandoff(mmioBase);
        if (hoStatus != AhciStatus::Ok)
            return hoStatus;
        if (!m_block.initialize(mmioBase, dmaVirt, dmaPhys, portIndex)) {
            if (!m_block.isPortFaulted())
                zeroDmaBuffer(dmaVirt, len);
            return AhciStatus::HardwareError;
        }
        m_portIndex   = portIndex;
        m_dmaVirt     = dmaVirt;
        m_initialized = true;
        return AhciStatus::Ok;
    }

    /// @brief Execute handoff, validate aperture and `DMA`, and start the first active `SATA` port.
    /// @param mmioBase Mapped virtual base address of `ABAR` (`BAR5`).
    /// @param apertureBytes Mapped byte length (`2 kB` for sSATA or `4 kB` standard).
    /// @param dmaVirt Virtual base address of the contiguous `DMA` buffer pool.
    /// @param dmaPhys Physical base address of `dmaVirt`.
    /// @param preferredPort Preferred port index tried before scanning (`default 1`).
    /// @return `AhciStatus::Ok` on success, or a typed error code.
    /// @satisfies VICTORIOS-DRV-C610AHCI-003-02
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - forwards non-const dmaVirt handle
    AhciStatus initializeFirstAvailable(uintptr_t mmioBase, uint32_t apertureBytes, uint8_t* dmaVirt, uint64_t dmaPhys,
        uint8_t preferredPort = 1U) noexcept
    {
        m_initialized   = false;
        m_apertureBytes = apertureBytes;
        m_mmioBase      = mmioBase;
        if ((mmioBase == 0U) || (dmaVirt == nullptr) || (preferredPort >= maxPortsForAperture(apertureBytes)))
            return AhciStatus::InvalidArgument;
        const uint32_t cap = Mmio::read32(mmioBase, kRegCap);
        const uint64_t len = static_cast<uint64_t>(victorios::hal::kAhciDmaPages) * 4096ULL;
        if (!isDmaRangeValid(dmaPhys, len, cap))
            return AhciStatus::DmaRangeError;
        const AhciStatus hoStatus = performBiosHandoff(mmioBase);
        if (hoStatus != AhciStatus::Ok)
            return hoStatus;
        const uint8_t maxPorts = maxPortsForAperture(apertureBytes);
        if (!m_block.initializeFirstAvailable(mmioBase, dmaVirt, dmaPhys, preferredPort, maxPorts)) {
            if (!m_block.isPortFaulted())
                zeroDmaBuffer(dmaVirt, len);
            return AhciStatus::HardwareError;
        }
        m_portIndex   = m_block.portIndex();
        m_dmaVirt     = dmaVirt;
        m_initialized = true;
        return AhciStatus::Ok;
    }

    /// @brief Read `count` 512-byte sectors into `dst`, zeroing bounce memory on failure.
    /// @param lba Zero-based starting logical sector index.
    /// @param count Number of sectors to read.
    /// @param dst Destination byte span.
    /// @return `AhciStatus::Ok` or a typed error code.
    /// @satisfies VICTORIOS-DRV-C610AHCI-003-03
    AhciStatus readSectors(uint64_t lba, uint32_t count, victorios::types::Span<uint8_t> dst) const noexcept
    {
        if (!m_initialized)
            return AhciStatus::NotInitialized;
        return m_block.readSectors(lba, count, dst) ? AhciStatus::Ok : AhciStatus::HardwareError;
    }

    /// @brief Write `count` 512-byte sectors from `src` to disk.
    /// @param lba Zero-based starting logical sector index.
    /// @param count Number of sectors to write.
    /// @param src Source byte span.
    /// @return `AhciStatus::Ok` or a typed error code.
    /// @satisfies VICTORIOS-DRV-C610AHCI-003-03
    AhciStatus writeSectors(uint64_t lba, uint32_t count, victorios::types::Span<const uint8_t> src) const noexcept
    {
        if (!m_initialized)
            return AhciStatus::NotInitialized;
        return m_block.writeSectors(lba, count, src) ? AhciStatus::Ok : AhciStatus::HardwareError;
    }

    /// @brief Flush volatile drive write caches.
    /// @return `AhciStatus::Ok` or a typed error code.
    /// @satisfies VICTORIOS-DRV-C610AHCI-003-03
    AhciStatus flush() const noexcept
    {
        if (!m_initialized)
            return AhciStatus::NotInitialized;
        return m_block.flush() ? AhciStatus::Ok : AhciStatus::HardwareError;
    }

    /// @brief Acknowledge pending interrupt status bits for the active port.
    /// @return Captured `PxIS` bitmask before acknowledgement.
    /// @satisfies VICTORIOS-DRV-C610AHCI-003-04
    uint32_t acknowledgeInterrupt() const noexcept
    {
        return m_initialized ? m_block.acknowledgeInterrupt() : 0U;
    }

    /// @brief Toggle global and per-port interrupt masks cleanly.
    /// @param enabled True to enable interrupts, false to mask them.
    /// @satisfies VICTORIOS-DRV-C610AHCI-003-04
    void setInterruptsEnabled(bool enabled) const noexcept
    {
        if (m_initialized)
            m_block.setInterruptsEnabled(enabled);
    }

    /// @brief Report whether the controller initialised cleanly.
    /// @return True after `initialize()` returns `AhciStatus::Ok`.
    /// @satisfies VICTORIOS-DRV-C610AHCI-003-01
    bool isInitialized() const noexcept
    {
        return m_initialized;
    }

    /// @brief Return total disk capacity in 512-byte sectors.
    /// @return Sector count, or zero when uninitialised.
    /// @satisfies VICTORIOS-DRV-C610AHCI-003-01
    uint64_t sectorCount() const noexcept
    {
        return m_initialized ? m_block.sectorCount() : 0ULL;
    }

private:
    /// @brief Request OS ownership when `CAP2.BOH` is advertised by hardware.
    /// @param mmioBase Mapped virtual `ABAR` base address.
    /// @return `AhciStatus::Ok` when handoff succeeds or is unnecessary.
    /// @satisfies VICTORIOS-DRV-C610AHCI-003-04
    static AhciStatus performBiosHandoff(uintptr_t mmioBase) noexcept
    {
        const uint32_t cap2 = Mmio::read32(mmioBase, kRegCap2);
        if ((cap2 & kCap2Boh) == 0U)
            return AhciStatus::Ok;
        const uint32_t bohc = Mmio::read32(mmioBase, kRegBohc);
        if (isBiosHandoffComplete(bohc))
            return AhciStatus::Ok;
        Mmio::write32(mmioBase, kRegBohc, (bohc & ~(1U << 3U)) | kBohcOos);
        for (uint32_t i = 0U; i < PollLimit; ++i) {
            if (isBiosHandoffComplete(Mmio::read32(mmioBase, kRegBohc)))
                return AhciStatus::Ok;
        }
        return AhciStatus::HandoffTimeout;
    }

    /// @brief Zero a contiguous `DMA` buffer region defensively.
    /// @param ptr Pointer to the buffer start.
    /// @param len Byte length to overwrite with zeros.
    /// @satisfies VICTORIOS-DRV-C610AHCI-003-04
    static void zeroDmaBuffer(uint8_t* ptr, uint64_t len) noexcept
    {
        if (ptr == nullptr)
            return;
        for (uint64_t i = 0ULL; i < len; ++i)
            ptr[i] = 0U;
    }

    /// @brief Underlying verified core `AHCI` block engine.
    victorios::hal::AhciBlock<Mmio> m_block {};
    /// @brief Mapped virtual `ABAR` base address.
    uintptr_t m_mmioBase { 0U };
    /// @brief Mapped `DMA` buffer pool virtual address.
    uint8_t* m_dmaVirt { nullptr };
    /// @brief Validated aperture length in bytes.
    uint32_t m_apertureBytes { kStdAbarBytes };
    /// @brief Active port index.
    uint8_t m_portIndex { 0U };
    /// @brief Initialisation state flag.
    bool m_initialized { false };
};

} // namespace storage::intel::c610_ahci
