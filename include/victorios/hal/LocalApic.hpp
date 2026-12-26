#pragma once

#include "victorios/hal/PortIo.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stdint.h>

namespace victorios::hal {

/// @brief Master 8259 Programmable Interrupt Controller (PIC) command I/O port.
inline constexpr uint16_t kPic1CommandPort = 0x0020U;

/// @brief Master 8259 PIC data I/O port.
inline constexpr uint16_t kPic1DataPort = 0x0021U;

/// @brief Slave 8259 PIC command I/O port.
inline constexpr uint16_t kPic2CommandPort = 0x00A0U;

/// @brief Slave 8259 PIC data I/O port.
inline constexpr uint16_t kPic2DataPort = 0x00A1U;

/// @brief Model-Specific Register (MSR) address for IA32_APIC_BASE.
inline constexpr uint32_t kApicBaseMsr = 0x0000001BU;

/// @brief Global Advanced Programmable Interrupt Controller (APIC) enable bit inside IA32_APIC_BASE (bit 11).
inline constexpr uint64_t kApicBaseEnableBit = 1ULL << 11U;

/// @brief Local APIC (LAPIC) identifier register offset.
inline constexpr uint32_t kLapicRegId = 0x0020U;

/// @brief LAPIC End-Of-Interrupt (EOI) register offset.
inline constexpr uint32_t kLapicRegEoi = 0x00B0U;

/// @brief LAPIC Spurious Interrupt Vector Register (SVR) offset.
inline constexpr uint32_t kLapicRegSpurious = 0x00F0U;

/// @brief LAPIC Local Vector Table (LVT) timer register offset.
inline constexpr uint32_t kLapicRegTimerLvt = 0x0320U;

/// @brief LAPIC timer initial count register offset.
inline constexpr uint32_t kLapicRegTimerInitialCount = 0x0380U;

/// @brief LAPIC timer current count register offset.
inline constexpr uint32_t kLapicRegTimerCurrentCount = 0x0390U;

/// @brief LAPIC timer divide configuration register offset.
inline constexpr uint32_t kLapicRegTimerDivide = 0x03E0U;

/// @brief LAPIC Interrupt Command Register (`ICR`) low 32-bit offset.
inline constexpr uint32_t kLapicRegIcrLow = 0x0300U;

/// @brief LAPIC Interrupt Command Register (`ICR`) high 32-bit offset.
inline constexpr uint32_t kLapicRegIcrHigh = 0x0310U;

/// @brief ICR delivery mode encoding for `INIT` inter-processor interrupts.
inline constexpr uint32_t kLapicIcrDeliveryInit = 0x00000500U;

/// @brief ICR delivery mode encoding for `SIPI` startup interrupts.
inline constexpr uint32_t kLapicIcrDeliveryStartup = 0x00000600U;

/// @brief ICR level assert flag (bit 14).
inline constexpr uint32_t kLapicIcrLevelAssert = 0x00004000U;

/// @brief ICR level trigger mode flag (bit 15).
inline constexpr uint32_t kLapicIcrTriggerLevel = 0x00008000U;

/// @brief ICR delivery status busy bit (bit 12).
inline constexpr uint32_t kLapicIcrDeliveryPending = 0x00001000U;

/// @brief SVR software enable bit (bit 8).
inline constexpr uint32_t kLapicSpuriousEnableBit = 1U << 8U;

/// @brief LVT timer periodic mode bit (bit 17).
inline constexpr uint32_t kLapicTimerPeriodicBit = 1U << 17U;

/// @brief Default LAPIC timer divider code selecting divide-by-16.
inline constexpr uint32_t kLapicTimerDivideBy16 = 0x00000003U;

/// @brief Remap both legacy 8259 PIC chips out of exception vectors and mask all interrupt lines.
/// @tparam Io Port I/O backend that satisfies PortIoDevice.
/// @satisfies VICTORIOS-SMP-002
template <PortIoDevice Io> inline void maskLegacyPic() noexcept
{
    Io::writeByte(kPic1CommandPort, 0x11U);
    Io::writeByte(kPic2CommandPort, 0x11U);
    Io::writeByte(kPic1DataPort, 0x20U);
    Io::writeByte(kPic2DataPort, 0x28U);
    Io::writeByte(kPic1DataPort, 0x04U);
    Io::writeByte(kPic2DataPort, 0x02U);
    Io::writeByte(kPic1DataPort, 0x01U);
    Io::writeByte(kPic2DataPort, 0x01U);
    Io::writeByte(kPic1DataPort, 0xFFU);
    Io::writeByte(kPic2DataPort, 0xFFU);
}

/// @brief Concept that defines 32-bit Memory-Mapped Input/Output (MMIO) register access.
template <typename T>
concept MmioDevice = requires(uintptr_t base, uint32_t offset, uint32_t value) {
    { T::read32(base, offset) } -> victorios::types::SameAs<uint32_t>;
    { T::write32(base, offset, value) } -> victorios::types::SameAs<void>;
};

/// @brief Concept that defines 32-bit and 64-bit MMIO register access.
template <typename T>
concept Mmio64Device = MmioDevice<T> && requires(uintptr_t base, uint32_t offset, uint64_t value) {
    { T::read64(base, offset) } -> victorios::types::SameAs<uint64_t>;
    { T::write64(base, offset, value) } -> victorios::types::SameAs<void>;
};

/// @brief Native volatile 32-bit and 64-bit MMIO backend for hardware registers.
/// @satisfies VICTORIOS-SMP-002
struct VolatileMmio {
    /// @brief Read a 32-bit register from base + offset using volatile semantics.
    /// @param base Virtual base address of the MMIO page.
    /// @param offset Register byte offset from base.
    /// @return 32-bit register value.
    static inline uint32_t read32(uintptr_t base, uint32_t offset) noexcept
    {
        return *__builtin_bit_cast(const volatile uint32_t*, static_cast<uintptr_t>(base + offset));
    }

    /// @brief Write a 32-bit register at base + offset using volatile semantics.
    /// @param base Virtual base address of the MMIO page.
    /// @param offset Register byte offset from base.
    /// @param value 32-bit value to write.
    static inline void write32(uintptr_t base, uint32_t offset, uint32_t value) noexcept
    {
        *__builtin_bit_cast(volatile uint32_t*, static_cast<uintptr_t>(base + offset)) = value;
    }

    /// @brief Read a 64-bit register from base + offset using volatile semantics.
    /// @param base Virtual base address of the MMIO page.
    /// @param offset Register byte offset from base.
    /// @return 64-bit register value.
    static inline uint64_t read64(uintptr_t base, uint32_t offset) noexcept
    {
        return *__builtin_bit_cast(const volatile uint64_t*, static_cast<uintptr_t>(base + offset));
    }

    /// @brief Write a 64-bit register at base + offset using volatile semantics.
    /// @param base Virtual base address of the MMIO page.
    /// @param offset Register byte offset from base.
    /// @param value 64-bit value to write.
    static inline void write64(uintptr_t base, uint32_t offset, uint64_t value) noexcept
    {
        *__builtin_bit_cast(volatile uint64_t*, static_cast<uintptr_t>(base + offset)) = value;
    }
};

static_assert(MmioDevice<VolatileMmio>, "VolatileMmio must satisfy MmioDevice");
static_assert(Mmio64Device<VolatileMmio>, "VolatileMmio must satisfy Mmio64Device");

/// @brief Concept-parameterized Local APIC driver supporting host unit testing.
/// @tparam Mmio Register access backend that satisfies MmioDevice.
/// @satisfies VICTORIOS-SMP-002
template <MmioDevice Mmio> class LocalApic {
public:
    /// @brief Construct a LocalApic driver bound to a mapped virtual MMIO base address.
    /// @param baseAddress Mapped virtual base address of the LAPIC register page.
    explicit constexpr LocalApic(uintptr_t baseAddress = 0U) noexcept
        : m_baseAddress(baseAddress)
    {
    }

    /// @brief Enable the LAPIC through the Spurious Interrupt Vector Register (SVR).
    /// @param spuriousVector Interrupt vector number for spurious APIC events.
    void initialize(uint8_t spuriousVector = 0xFFU) const noexcept
    {
        Mmio::write32(
            m_baseAddress, kLapicRegSpurious, kLapicSpuriousEnableBit | static_cast<uint32_t>(spuriousVector));
    }

    /// @brief Start the LAPIC timer in periodic mode with a given vector and initial count.
    /// @param vector Interrupt vector number delivered on each timer expiration.
    /// @param initialCount Countdown ticks per period.
    /// @param divideConfig Timer clock divider register value; defaults to divide-by-16.
    void startPeriodicTimer(
        uint8_t vector, uint32_t initialCount, uint32_t divideConfig = kLapicTimerDivideBy16) const noexcept
    {
        Mmio::write32(m_baseAddress, kLapicRegTimerDivide, divideConfig);
        Mmio::write32(m_baseAddress, kLapicRegTimerLvt, kLapicTimerPeriodicBit | static_cast<uint32_t>(vector));
        Mmio::write32(m_baseAddress, kLapicRegTimerInitialCount, initialCount);
    }

    /// @brief Signal completion of an interrupt service routine to the LAPIC.
    void sendEndOfInterrupt() const noexcept
    {
        Mmio::write32(m_baseAddress, kLapicRegEoi, 0U);
    }

    /// @brief Read the current LAPIC timer countdown register.
    /// @return Remaining timer ticks.
    uint32_t readCurrentCount() const noexcept
    {
        return Mmio::read32(m_baseAddress, kLapicRegTimerCurrentCount);
    }

    /// @brief Read the hardware LAPIC identifier field.
    /// @return 8-bit APIC ID from bits [31:24].
    uint32_t readId() const noexcept
    {
        return Mmio::read32(m_baseAddress, kLapicRegId) >> 24U;
    }

    /// @brief Send an `INIT` inter-processor interrupt to target APIC ID `destApicId`.
    /// @param destApicId 8-bit destination Local APIC hardware identifier.
    void sendInitIpi(uint8_t destApicId) const noexcept
    {
        Mmio::write32(m_baseAddress, kLapicRegIcrHigh, static_cast<uint32_t>(destApicId) << 24U);
        Mmio::write32(
            m_baseAddress, kLapicRegIcrLow, kLapicIcrDeliveryInit | kLapicIcrLevelAssert | kLapicIcrTriggerLevel);
    }

    /// @brief Send a startup `SIPI` interrupt referencing 4 kB page `startPageVector`.
    /// @param destApicId 8-bit destination Local APIC hardware identifier.
    /// @param startPageVector Physical trampoline start page divided by `4096`.
    void sendStartupIpi(uint8_t destApicId, uint8_t startPageVector) const noexcept
    {
        Mmio::write32(m_baseAddress, kLapicRegIcrHigh, static_cast<uint32_t>(destApicId) << 24U);
        Mmio::write32(
            m_baseAddress, kLapicRegIcrLow, kLapicIcrDeliveryStartup | static_cast<uint32_t>(startPageVector));
    }

    /// @brief Send a fixed-vector inter-processor interrupt (`IPI`) to `destApicId`.
    /// @param destApicId 8-bit destination Local APIC hardware identifier.
    /// @param vector Interrupt descriptor table vector number delivered to the target core.
    void sendFixedIpi(uint8_t destApicId, uint8_t vector) const noexcept
    {
#if defined(__x86_64__) && (__STDC_HOSTED__ == 0)
        uint64_t savedFlags = 0ULL;
        asm volatile("pushfq; popq %0; cli" : "=r"(savedFlags) : : "memory");
        for (uint32_t wait = 0U; (wait < 65536U) && isIpiPending(); ++wait) {
            asm volatile("pause");
        }
#endif
        Mmio::write32(m_baseAddress, kLapicRegIcrHigh, static_cast<uint32_t>(destApicId) << 24U);
        Mmio::write32(m_baseAddress, kLapicRegIcrLow, static_cast<uint32_t>(vector));
#if defined(__x86_64__) && (__STDC_HOSTED__ == 0)
        if ((savedFlags & (1ULL << 9U)) != 0ULL) {
            asm volatile("sti" : : : "memory");
        }
#endif
    }

    /// @brief Check whether the previous `IPI` command is still pending delivery.
    /// @return True when the `ICR` delivery status bit equals one.
    bool isIpiPending() const noexcept
    {
        return (Mmio::read32(m_baseAddress, kLapicRegIcrLow) & kLapicIcrDeliveryPending) != 0U;
    }

private:
    /// @brief Mapped virtual base address of the LAPIC MMIO register page.
    uintptr_t m_baseAddress;
};

} // namespace victorios::hal
