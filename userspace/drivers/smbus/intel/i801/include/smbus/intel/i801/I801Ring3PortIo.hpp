#pragma once

#include "SyscallStubs.hpp"
#include "smbus/intel/i801/I801Driver.hpp"

#include <stdint.h>

namespace smbus::intel::i801 {

/// @brief Default Ring-3 capability slot authorising Intel I801 port I/O access.
/// @satisfies VICTORIOS-DRV-I801-004-01
inline constexpr uint32_t kDefaultI801PortCapSlot = 8U;

/// @brief Ring-3 port I/O transport backed by kernel `IoPort` capability syscalls.
/// @tparam PortCapSlot Caller CNode slot holding the authorised `IoPort` capability.
/// @satisfies VICTORIOS-DRV-I801-004-01
template <uint32_t PortCapSlot = kDefaultI801PortCapSlot> struct Ring3I801PortIo {
    /// @brief Read one byte from an authorised I801 SMBus I/O port.
    /// @param port 16-bit x86 I/O port address inside BAR4 bounds.
    /// @return Byte read from hardware, or `0xFF` on capability error (fail-closed).
    /// @satisfies VICTORIOS-DRV-I801-004-01
    static uint8_t readByte(uint16_t port) noexcept
    {
        const int64_t rc = victorios::user::sysPortReadByte(PortCapSlot, port);
        return (rc >= 0LL) ? static_cast<uint8_t>(static_cast<uint64_t>(rc) & 0xFFULL) : static_cast<uint8_t>(0xFFU);
    }

    /// @brief Write one byte to an authorised I801 SMBus I/O port.
    /// @param port 16-bit x86 I/O port address inside BAR4 bounds.
    /// @param value Byte value emitted to the SMBus controller.
    /// @satisfies VICTORIOS-DRV-I801-004-02
    static void writeByte(uint16_t port, uint8_t value) noexcept
    {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification, register read, or cleanup
        (void)victorios::user::sysPortWriteByte(PortCapSlot, port, value);
    }
};

static_assert(
    victorios::hal::PortIoDevice<Ring3I801PortIo<>>, "Ring3I801PortIo must satisfy victorios::hal::PortIoDevice");

/// @brief Default Ring-3 Intel I801 controller bound to capability-confined port I/O.
/// @satisfies VICTORIOS-DRV-I801-004-02
using Ring3I801Controller = I801Driver<Ring3I801PortIo<>>;

} // namespace smbus::intel::i801
