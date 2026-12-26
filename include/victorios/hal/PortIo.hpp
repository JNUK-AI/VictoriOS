#pragma once

#include "victorios/types/Freestanding.hpp"

#include <stdint.h>

/// @brief Hardware Abstraction Layer (HAL) primitives for x86_64 Input/Output (I/O) ports and consoles.
namespace victorios::hal {

/// @brief Quick Emulator (QEMU) isa-debug-exit I/O port for automated test exit signalling.
inline constexpr uint16_t kQemuDebugExitPort = 0x00F4U;

/// @brief Value that the kernel writes to kQemuDebugExitPort on success (QEMU exits with code 33).
inline constexpr uint8_t kQemuExitSuccessCode = 0x10U;

/// @brief Value that the kernel writes to kQemuDebugExitPort on failure (QEMU exits with code 35).
inline constexpr uint8_t kQemuExitFailureCode = 0x11U;

/// @brief Concept that defines static 8-bit x86 port I/O operations for testable HAL drivers.
template <typename T>
concept PortIoDevice = requires(uint16_t port, uint8_t value) {
    { T::writeByte(port, value) } -> victorios::types::SameAs<void>;
    { T::readByte(port) } -> victorios::types::SameAs<uint8_t>;
};

/// @brief Concept that defines static 32-bit x86 port IO operations for Peripheral Component Interconnect (`PCI`)
/// drivers.
template <typename T>
concept PortIo32Device = requires(uint16_t port, uint32_t value) {
    { T::writeDword(port, value) } -> victorios::types::SameAs<void>;
    { T::readDword(port) } -> victorios::types::SameAs<uint32_t>;
};

/// @brief Native x86_64 port I/O implementation that runs `inb`, `outb`, `inl`, and `outl` instructions.
/// @satisfies VICTORIOS-SMP-001-04
struct X86PortIo {
    /// @brief Write a single byte to an x86 I/O port.
    /// @param port 16-bit I/O port address.
    /// @param value Byte value to emit on the I/O bus.
    static inline void writeByte(uint16_t port, uint8_t value) noexcept
    {
#if defined(__x86_64__)
        asm volatile("outb %0, %1" : : "a"(value), "Nd"(port) : "memory");
#else
        (void)port;
        (void)value;
#endif
    }

    /// @brief Read a single byte from an x86 I/O port.
    /// @param port 16-bit I/O port address.
    /// @return Byte value from the I/O bus.
    static inline uint8_t readByte(uint16_t port) noexcept
    {
        uint8_t result = 0U;
#if defined(__x86_64__)
        asm volatile("inb %1, %0" : "=a"(result) : "Nd"(port) : "memory");
#else
        (void)port;
#endif
        return result;
    }

    /// @brief Write a 32-bit doubleword to an x86 IO port.
    /// @param port 16-bit IO port address.
    /// @param value 32-bit value to emit on the IO bus.
    static inline void writeDword(uint16_t port, uint32_t value) noexcept
    {
#if defined(__x86_64__)
        asm volatile("outl %0, %1" : : "a"(value), "Nd"(port) : "memory");
#else
        (void)port;
        (void)value;
#endif
    }

    /// @brief Read a 32-bit doubleword from an x86 IO port.
    /// @param port 16-bit IO port address.
    /// @return 32-bit value from the IO bus.
    static inline uint32_t readDword(uint16_t port) noexcept
    {
        uint32_t result = 0U;
#if defined(__x86_64__)
        asm volatile("inl %1, %0" : "=a"(result) : "Nd"(port) : "memory");
#else
        (void)port;
#endif
        return result;
    }
};

static_assert(PortIoDevice<X86PortIo>, "X86PortIo must satisfy PortIoDevice");
static_assert(PortIo32Device<X86PortIo>, "X86PortIo must satisfy PortIo32Device");

} // namespace victorios::hal
