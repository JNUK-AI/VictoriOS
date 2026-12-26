#pragma once

#include "victorios/hal/LocalApic.hpp"

#include <stdint.h>

namespace victorios::hal {

/// @brief Default physical base address of the primary Input/Output Advanced Programmable Interrupt Controller
/// (`IOAPIC`).
inline constexpr uint64_t kIoApicDefaultPhys = 0xFEC00000ULL;

/// @brief IOAPIC Register Select (`IOREGSEL`) memory-mapped offset.
inline constexpr uint32_t kIoApicRegSel = 0x00U;

/// @brief IOAPIC Input/Output Window (`IOWIN`) memory-mapped offset.
inline constexpr uint32_t kIoApicRegWin = 0x10U;

/// @brief IOAPIC identification register index.
inline constexpr uint32_t kIoApicRegId = 0x00U;

/// @brief IOAPIC version and maximum redirection count register index.
inline constexpr uint32_t kIoApicRegVer = 0x01U;

/// @brief IOAPIC arbitration register index.
inline constexpr uint32_t kIoApicRegArb = 0x02U;

/// @brief Base indirect register index for the 64-bit redirection table (`IOREDTBL0`).
inline constexpr uint32_t kIoApicRedTblBase = 0x10U;

/// @brief Redirection entry polarity flag selecting active-low interrupt assertion (bit 13).
inline constexpr uint64_t kIoApicFlagActiveLow = 1ULL << 13U;

/// @brief Redirection entry trigger mode flag selecting level-sensitive interrupts (bit 15).
inline constexpr uint64_t kIoApicFlagLevelTriggered = 1ULL << 15U;

/// @brief Redirection entry interrupt mask flag suppressing delivery to the Local Advanced Programmable Interrupt
/// Controller (`APIC`, bit 16).
inline constexpr uint64_t kIoApicFlagMasked = 1ULL << 16U;

/// @brief Encode a 64-bit IOAPIC redirection entry from vector, target `APIC` ID, and trigger attributes.
/// @param vector Destination x86 interrupt vector (`32..254`).
/// @param destApicId 8-bit destination Local `APIC` hardware identifier.
/// @param activeLow True for active-low polarity, or false for active-high.
/// @param levelTriggered True for level-triggered signalling, or false for edge-triggered.
/// @param masked True to mask pin delivery initially.
/// @return Encoded 64-bit IOAPIC redirection entry word.
/// @satisfies VICTORIOS-SMP-001-03
constexpr uint64_t encodeIoApicRedirEntry(
    uint8_t vector, uint8_t destApicId, bool activeLow, bool levelTriggered, bool masked) noexcept
{
    uint64_t entry = static_cast<uint64_t>(vector) | (static_cast<uint64_t>(destApicId) << 56U);
    if (activeLow)
        entry |= kIoApicFlagActiveLow;
    if (levelTriggered)
        entry |= kIoApicFlagLevelTriggered;
    if (masked)
        entry |= kIoApicFlagMasked;
    return entry;
}

/// @brief Configuration parameters for routing one IOAPIC input pin.
/// @satisfies VICTORIOS-SMP-001-03
struct IoApicRouteConfig {
    /// @brief Target CPU Interrupt Descriptor Table (`IDT`) interrupt vector.
    uint8_t vector { 0U };
    /// @brief Target CPU Local `APIC` identifier.
    uint8_t destApicId { 0U };
    /// @brief True for active-low polarity.
    bool activeLow { false };
    /// @brief True for level-triggered signalling.
    bool levelTriggered { false };
    /// @brief True to leave the pin masked after programming.
    bool masked { false };
};

/// @brief Concept-parameterized x86_64 IOAPIC controller driver supporting host unit testing.
/// @tparam Mmio 32-bit MMIO transport satisfying `MmioDevice`.
/// @satisfies VICTORIOS-SMP-001-03
template <MmioDevice Mmio> class IoApic {
public:
    /// @brief Construct an uninitialized IOAPIC driver instance.
    constexpr IoApic() noexcept = default;

    /// @brief Probe the IOAPIC MMIO window, read pin capacity, and mask all pins cleanly.
    /// @param mmioBase Mapped virtual base address of the IOAPIC register page.
    /// @param gsiBase First Global System Interrupt (`GSI`) number managed by this controller.
    /// @return True when initialisation succeeds with valid MMIO base and pin capacity.
    bool initialize(uintptr_t mmioBase, uint32_t gsiBase = 0U) noexcept
    {
        if (mmioBase == 0U)
            return false;

        m_mmioBase            = mmioBase;
        m_gsiBase             = gsiBase;
        m_id                  = (readReg(kIoApicRegId) >> 24U) & 0x0FU;
        const uint32_t verReg = readReg(kIoApicRegVer);
        m_version             = verReg & 0xFFU;
        m_entryCount          = static_cast<uint8_t>(((verReg >> 16U) & 0xFFU) + 1U);
        if ((m_entryCount == 0U) || (m_entryCount > 64U)) {
            m_initialized = false;
            return false;
        }

        m_initialized = true;
        for (uint8_t pin = 0U; pin < m_entryCount; ++pin)
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
            (void)routeIrq(pin, IoApicRouteConfig { static_cast<uint8_t>(0x20U + pin), 0U, false, false, true });
        return true;
    }

    /// @brief Configure a redirection entry for one IOAPIC input pin.
    /// @param pin Zero-based IOAPIC input pin strictly below `entryCount()`.
    /// @param config Vector, destination APIC ID, polarity, trigger, and mask settings.
    /// @return True when the pin is valid and programmed cleanly.
    bool routeIrq(uint8_t pin, const IoApicRouteConfig& config) const noexcept
    {
        if (!m_initialized || (pin >= m_entryCount))
            return false;
        const uint64_t entry = encodeIoApicRedirEntry(
            config.vector, config.destApicId, config.activeLow, config.levelTriggered, config.masked);
        writeRedirEntry(pin, entry);
        return true;
    }

    /// @brief Suppress interrupt delivery on an IOAPIC input pin.
    /// @param pin Zero-based IOAPIC input pin strictly below `entryCount()`.
    /// @return True when masked cleanly, or false on uninitialized state or invalid pin.
    bool maskPin(uint8_t pin) const noexcept
    {
        if (!m_initialized || (pin >= m_entryCount))
            return false;
        const uint32_t regLow = kIoApicRedTblBase + static_cast<uint32_t>(pin) * 2U;
        const uint32_t low    = readReg(regLow);
        writeReg(regLow, low | static_cast<uint32_t>(kIoApicFlagMasked));
        return true;
    }

    /// @brief Enable interrupt delivery on an IOAPIC input pin.
    /// @param pin Zero-based IOAPIC input pin strictly below `entryCount()`.
    /// @return True when unmasked cleanly, or false on uninitialized state or invalid pin.
    bool unmaskPin(uint8_t pin) const noexcept
    {
        if (!m_initialized || (pin >= m_entryCount))
            return false;
        const uint32_t regLow = kIoApicRedTblBase + static_cast<uint32_t>(pin) * 2U;
        const uint32_t low    = readReg(regLow);
        writeReg(regLow, low & ~static_cast<uint32_t>(kIoApicFlagMasked));
        return true;
    }

    /// @brief Read the 64-bit redirection entry programmed for `pin`.
    /// @param pin Zero-based IOAPIC input pin strictly below `entryCount()`.
    /// @return Encoded 64-bit redirection entry, or all ones when uninitialized or out of range.
    uint64_t readRedirEntry(uint8_t pin) const noexcept
    {
        if (!m_initialized || (pin >= m_entryCount))
            return UINT64_MAX;
        const uint32_t regLow = kIoApicRedTblBase + static_cast<uint32_t>(pin) * 2U;
        const uint32_t low    = readReg(regLow);
        const uint32_t high   = readReg(regLow + 1U);
        return static_cast<uint64_t>(low) | (static_cast<uint64_t>(high) << 32U);
    }

    /// @brief Report whether `initialize()` completed cleanly.
    /// @return True when the IOAPIC MMIO page is initialised.
    bool isInitialized() const noexcept
    {
        return m_initialized;
    }

    /// @brief Return the hardware IOAPIC identifier read from register `0`.
    /// @return Four-bit IOAPIC identifier.
    uint32_t id() const noexcept
    {
        return m_id;
    }

    /// @brief Return the hardware IOAPIC implementation version byte.
    /// @return Eight-bit version number.
    uint32_t version() const noexcept
    {
        return m_version;
    }

    /// @brief Return the number of redirection pins supported by this IOAPIC.
    /// @return Pin count in `[1..64]`, or zero before initialisation.
    uint8_t entryCount() const noexcept
    {
        return m_entryCount;
    }

    /// @brief Return the first GSI number managed by this IOAPIC.
    /// @return Base GSI number passed to `initialize()`.
    uint32_t gsiBase() const noexcept
    {
        return m_gsiBase;
    }

private:
    /// @brief Read one 32-bit indirect IOAPIC register through `IOREGSEL` and `IOWIN`.
    /// @param reg Indirect register index.
    /// @return 32-bit register contents.
    uint32_t readReg(uint32_t reg) const noexcept
    {
        Mmio::write32(m_mmioBase, kIoApicRegSel, reg);
        return Mmio::read32(m_mmioBase, kIoApicRegWin);
    }

    /// @brief Write one 32-bit indirect IOAPIC register through `IOREGSEL` and `IOWIN`.
    /// @param reg Indirect register index.
    /// @param value 32-bit value to write.
    void writeReg(uint32_t reg, uint32_t value) const noexcept
    {
        Mmio::write32(m_mmioBase, kIoApicRegSel, reg);
        Mmio::write32(m_mmioBase, kIoApicRegWin, value);
    }

    /// @brief Write one 64-bit redirection entry while keeping the entry masked during updates.
    /// @param pin Zero-based redirection pin index.
    /// @param entry Complete 64-bit redirection entry value.
    void writeRedirEntry(uint8_t pin, uint64_t entry) const noexcept
    {
        const uint32_t regLow = kIoApicRedTblBase + static_cast<uint32_t>(pin) * 2U;
        writeReg(regLow, static_cast<uint32_t>(entry & 0xFFFFFFFFULL) | static_cast<uint32_t>(kIoApicFlagMasked));
        writeReg(regLow + 1U, static_cast<uint32_t>(entry >> 32U));
        writeReg(regLow, static_cast<uint32_t>(entry & 0xFFFFFFFFULL));
    }

    /// @brief Mapped virtual base address of the IOAPIC MMIO page.
    uintptr_t m_mmioBase { 0U };
    /// @brief Base GSI number assigned to pin zero.
    uint32_t m_gsiBase { 0U };
    /// @brief Hardware IOAPIC identifier.
    uint32_t m_id { 0U };
    /// @brief Hardware IOAPIC version byte.
    uint32_t m_version { 0U };
    /// @brief Supported redirection table entry count.
    uint8_t m_entryCount { 0U };
    /// @brief Initialisation state flag.
    bool m_initialized { false };
};

} // namespace victorios::hal
