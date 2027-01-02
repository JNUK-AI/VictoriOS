#pragma once

#include "SyscallStubs.hpp"
#include "victorios/abi/Syscall.hpp"
#include "victorios/boot/BootInfo.hpp"
#include "victorios/fs/TarArchive.hpp"
#include "victorios/hal/CmosRtc.hpp"
#include "victorios/hal/FramebufferConsole.hpp"
#include "victorios/hal/InputEvent.hpp"
#include "victorios/hal/LocalApic.hpp"
#include "victorios/hal/Ps2Keyboard.hpp"
#include "victorios/hal/Ps2Mouse.hpp"
#include "victorios/hal/Vt100Terminal.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Capability slot inside `drv.elf` holding the `GOP` framebuffer `MemoryFrame`.
inline constexpr uint32_t kDrvFbMmioCapSlot = 5U;

/// @brief Capability slot inside `drv.elf` holding the read-only framebuffer metadata page.
inline constexpr uint32_t kDrvFbInfoCapSlot = 6U;

/// @brief Scratch capability slot used to mint attenuated framebuffer replies.
inline constexpr uint32_t kDrvFbScratchCapSlot = 16U;

/// @brief Ring-3 port `I/O` adapter backed by kernel `IoPort` capability slot `4`.
/// @satisfies VICTORIOS-SRV-DRV-001-04
struct Ring3RtcPortIo {
    /// @brief Capability slot inside `drv.elf` authorising `CMOS` port access.
    static inline constexpr uint32_t kRtcCapSlot = 4U;

    /// @brief Write one byte to an authorised `CMOS` `RTC` port.
    /// @param port Target 16-bit `I/O` port number.
    /// @param value Byte value to emit on the port.
    static void writeByte(uint16_t port, uint8_t value) noexcept
    {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification or hardware register write
        (void)victorios::user::sysPortWriteByte(kRtcCapSlot, port, value);
    }

    /// @brief Read one byte from an authorised `CMOS` `RTC` port.
    /// @param port Target 16-bit `I/O` port number.
    /// @return Byte value read from hardware, or zero on capability error.
    static uint8_t readByte(uint16_t port) noexcept
    {
        const int64_t rc = victorios::user::sysPortReadByte(kRtcCapSlot, port);
        return static_cast<unsigned char>(
            rc >= 0LL ? static_cast<uint8_t>(static_cast<unsigned long long>(rc) & 0xFFLLU) : 0U);
    }
};

/// @brief Ring-3 port `I/O` adapter routing `PS/2` ports `0x60` and `0x64` to separate capabilities.
/// @satisfies VICTORIOS-SRV-DRV-001-08
struct Ring3Ps2PortIo {
    /// @brief Capability slot granting access solely to `PS/2` data port `0x60`.
    static inline constexpr uint32_t kDataCapSlot = 7U;
    /// @brief Capability slot granting access solely to `PS/2` status port `0x64`.
    static inline constexpr uint32_t kStatusCapSlot = 8U;

    /// @brief Write one byte to an authorised `PS/2` controller port.
    /// @param port Target 16-bit `I/O` port number.
    /// @param value Byte value to emit on the port.
    static void writeByte(uint16_t port, uint8_t value) noexcept
    {
        if (port == victorios::hal::kPs2DataPort)
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
            (void)victorios::user::sysPortWriteByte(kDataCapSlot, port, value);
        else if (port == victorios::hal::kPs2StatusPort)
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
            (void)victorios::user::sysPortWriteByte(kStatusCapSlot, port, value);
        else {
            // Ignore unauthorised port writes.
        }
    }

    /// @brief Read one byte from an authorised `PS/2` controller port.
    /// @param port Target 16-bit `I/O` port number.
    /// @return Byte value read from hardware, or zero for unauthorised ports.
    static uint8_t readByte(uint16_t port) noexcept
    {
        uint32_t slot = 0U;
        if (port == victorios::hal::kPs2DataPort)
            slot = kDataCapSlot;
        else if (port == victorios::hal::kPs2StatusPort)
            slot = kStatusCapSlot;
        else
            return 0U;
        const int64_t rc = victorios::user::sysPortReadByte(slot, port);
        return static_cast<unsigned char>(
            rc >= 0LL ? static_cast<uint8_t>(static_cast<unsigned long long>(rc) & 0xFFLLU) : 0U);
    }
};

static_assert(victorios::hal::PortIoDevice<Ring3RtcPortIo>, "Ring3RtcPortIo must satisfy PortIoDevice");
static_assert(victorios::hal::PortIoDevice<Ring3Ps2PortIo>, "Ring3Ps2PortIo must satisfy PortIoDevice");

/// @brief Runtime resources and console state owned by `drv.elf` in static `.bss`.
/// @satisfies VICTORIOS-SRV-DRV-001-04
struct DriverContext {
    /// @brief Shared `IPC` page between `vfs.elf` and `drv.elf`.
    victorios::ipc::SharedIpcBuffer* sharedBuf { nullptr };
    /// @brief Read-only `TAR` ramdisk base pointer.
    const uint8_t* ramdisk { nullptr };
    /// @brief Mapped byte size of the ramdisk image.
    uint64_t ramdiskBytes { 0ULL };
    /// @brief True when `etc/interactive` was detected in the ramdisk.
    bool interactiveMode { false };
    /// @brief True when console input operates in raw mode rather than canonical line mode.
    bool rawMode { false };
    /// @brief True while Bosun's Instant Diagnostics overlay owns the visible framebuffer.
    bool overlayActive { false };
    /// @brief True while a userspace display client owns exclusive framebuffer scanout.
    bool graphicsModeActive { false };
    /// @brief True after a `0xE0` extended scancode prefix for raw key events.
    bool rawExtPrefix { false };
    /// @brief Validated framebuffer metadata copied from read-only slot `6`.
    victorios::boot::FramebufferInfo fbInfo {};
    /// @brief Clipped linear framebuffer glyph renderer.
    victorios::hal::FramebufferConsole fbConsole {};
    /// @brief `VT100` terminal emulator backed by a `RAM` shadow cell grid.
    victorios::hal::Vt100Terminal terminal {};
    /// @brief UK `ISO` `QWERTY` Set 1 polling `PS/2` keyboard driver.
    victorios::hal::Ps2Keyboard<Ring3Ps2PortIo> keyboard {};
    /// @brief Auxiliary `PS/2` `IntelliMouse` decoder and initialiser.
    victorios::hal::Ps2Mouse<Ring3Ps2PortIo> mouse {};
    /// @brief Bounded `256`-entry raw keyboard and mouse event queue for `/dev/input0`.
    victorios::hal::InputEventQueue inputQueue {};
    /// @brief Canonical line-editing buffer shared across `PS/2` and `COM1` input.
    char lineBuf[256] {};
    /// @brief Valid byte count inside `lineBuf`.
    size_t lineLen { 0U };
    /// @brief Next unread byte offset inside `lineBuf`.
    size_t linePos { 0U };
    /// @brief True when a complete canonical line waits for `ConsoleRead`.
    bool lineReady { false };
    /// @brief True when `Ctrl-D` signalled end-of-file at an empty line.
    bool eofPending { false };
    /// @brief Raw-mode merged input ring buffer.
    char rawBuf[128] {};
    /// @brief Head index inside `rawBuf`.
    size_t rawHead { 0U };
    /// @brief Tail index inside `rawBuf`.
    size_t rawTail { 0U };
    /// @brief Valid byte count inside `rawBuf`.
    size_t rawCount { 0U };
    /// @brief Total bytes read from `COM1` since server start.
    uint64_t com1Bytes { 0ULL };
    /// @brief Total activations of Bosun's Instant Diagnostics overlay.
    uint64_t overlayCount { 0ULL };
    /// @brief Fault-injection stall mode (`0` none, `1` idle heartbeat stall, `2` in-flight stall).
    uint8_t faultStallMode { 0U };
    /// @brief True once this replica promoted from Hot-Standby after `-EINTR`.
    bool promotedFromStandby { false };
    /// @brief True once the one-shot stall fault injection triggered.
    bool stallTriggered { false };
};

/// @brief Return the singleton static driver server context stored in `.bss`.
/// @return Mutable reference to the driver server context.
/// @satisfies VICTORIOS-SRV-DRV-001-04
DriverContext& drvContext() noexcept;

/// @brief Poll `i8042` ports `0x64`/`0x60` and demultiplex keyboard and auxiliary mouse bytes.
/// @param ctx Active driver server context.
/// @satisfies VICTORIOS-SRV-DRV-001-04
void pollInputHardware(DriverContext& ctx) noexcept;

/// @brief Handle `DriverOp::FbGetInfo` writing geometry fields into `ctx.sharedBuf->data`.
/// @param ctx Active driver server context.
/// @param rep Outgoing driver reply message.
/// @satisfies VICTORIOS-SRV-DRV-001-04
void handleFbGetInfo(const DriverContext& ctx, victorios::ipc::IpcMessage& rep) noexcept;

/// @brief Handle `DriverOp::FbSetMode` switching between text and graphics ownership.
/// @param ctx Active driver server context.
/// @param modeArg `0` for text mode, `1` for graphics mode.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-SRV-DRV-001-04
uint64_t handleFbSetMode(DriverContext& ctx, uint64_t modeArg) noexcept;

/// @brief Handle `DriverOp::FbGetMapCap` delegating the framebuffer `MemoryFrame` capability.
/// @param ctx Active driver server context.
/// @param req Incoming driver request message.
/// @param rep Outgoing driver reply message.
/// @satisfies VICTORIOS-SRV-DRV-001-04
void handleFbGetMapCap(
    DriverContext& ctx, const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep) noexcept;

/// @brief Handle `DriverOp::FbRelease` restoring `VT100` blitting and redrawing the shadow grid.
/// @param ctx Active driver server context.
/// @return Always zero.
/// @satisfies VICTORIOS-SRV-DRV-001-04
uint64_t handleFbRelease(DriverContext& ctx) noexcept;

/// @brief Handle `DriverOp::InputRead` copying queued `16 B` raw input events into `ctx.sharedBuf->data`.
/// @param ctx Active driver server context.
/// @param requested Maximum byte count requested by the caller.
/// @return Byte count copied, or `kErrAgain` when no events wait.
/// @satisfies VICTORIOS-SRV-DRV-001-04
uint64_t handleInputRead(DriverContext& ctx, uint64_t requested) noexcept;

/// @brief Handle `DriverOp::InputPoll` returning `1` when raw input events wait.
/// @param ctx Active driver server context.
/// @return `1` when readable, `0` otherwise.
/// @satisfies VICTORIOS-SRV-DRV-001-04
uint64_t handleInputPoll(DriverContext& ctx) noexcept;

/// @brief Process one input byte through raw queuing or canonical line editing.
/// @param ctx Active driver server context.
/// @param ch Received ASCII byte.
/// @satisfies VICTORIOS-SRV-DRV-001-08
void processInputByte(DriverContext& ctx, char ch) noexcept;

/// @brief Ring-3 port `I/O` adapter backed by `i801` `SMBus` capability slot `9`.
/// @satisfies VICTORIOS-SRV-DRV-001-08
struct Ring3I801PortIo {
    /// @brief Write one byte to an authorised `SMBus` `I/O` port.
    /// @param port Target 16-bit `I/O` port number.
    /// @param value Byte payload to emit.
    static void writeByte(uint16_t port, uint8_t value) noexcept
    {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort Ring-3 port-I/O write
        (void)victorios::user::sysPortWriteByte(9U, port, value);
    }

    /// @brief Read one byte from an authorised `SMBus` `I/O` port.
    /// @param port Target 16-bit `I/O` port number.
    /// @return Byte value read from hardware, or zero on error.
    static uint8_t readByte(uint16_t port) noexcept
    {
        const int64_t rc = victorios::user::sysPortReadByte(9U, port);
        return static_cast<unsigned char>(
            rc >= 0LL ? static_cast<uint8_t>(static_cast<unsigned long long>(rc) & 0xFFLLU) : 0U);
    }
};

static_assert(victorios::hal::PortIoDevice<Ring3I801PortIo>, "Ring3I801PortIo must satisfy PortIoDevice");

/// @brief Ring-3 native-width `MMIO` adapter for `HDA` registers.
/// @satisfies VICTORIOS-SRV-DRV-001-08
struct Ring3HdaMmio final {
    /// @brief Read one 32-bit `MMIO` register at the given byte offset.
    /// @param base Mapped virtual base address.
    /// @param offset Register byte offset from `base`.
    /// @return Value read from hardware.
    static uint32_t read32(uintptr_t base, uint32_t offset) noexcept
    {
        return *__builtin_bit_cast(const volatile uint32_t*, base + static_cast<uintptr_t>(offset));
    }

    /// @brief Write one 32-bit `MMIO` register at the given byte offset.
    /// @param base Mapped virtual base address.
    /// @param offset Register byte offset from `base`.
    /// @param value Value to store.
    static void write32(uintptr_t base, uint32_t offset, uint32_t value) noexcept
    {
        *__builtin_bit_cast(volatile uint32_t*, base + static_cast<uintptr_t>(offset)) = value;
    }

    /// @brief Read one 16-bit `MMIO` register at the given byte offset.
    /// @param base Mapped virtual base address.
    /// @param offset Register byte offset from `base`.
    /// @return Value read from hardware.
    static uint16_t read16(uintptr_t base, uint32_t offset) noexcept
    {
        return *__builtin_bit_cast(const volatile uint16_t*, base + static_cast<uintptr_t>(offset));
    }

    /// @brief Write one 16-bit `MMIO` register at the given byte offset.
    /// @param base Mapped virtual base address.
    /// @param offset Register byte offset from `base`.
    /// @param value Value to store.
    static void write16(uintptr_t base, uint32_t offset, uint16_t value) noexcept
    {
        *__builtin_bit_cast(volatile uint16_t*, base + static_cast<uintptr_t>(offset)) = value;
    }

    /// @brief Write one 8-bit `MMIO` register at the given byte offset.
    /// @param base Mapped virtual base address.
    /// @param offset Register byte offset from `base`.
    /// @param value Value to store.
    static void write8(uintptr_t base, uint32_t offset, uint8_t value) noexcept
    {
        *__builtin_bit_cast(volatile uint8_t*, base + static_cast<uintptr_t>(offset)) = value;
    }
};

static_assert(victorios::hal::MmioDevice<Ring3HdaMmio>, "Ring3HdaMmio must satisfy MmioDevice");

/// @brief Probe and initialise optional `SMBus`, `xHCI`, `EHCI`, and `HDA` platform drivers.
/// @satisfies VICTORIOS-SRV-DRV-001-08
void initOptionalPlatformDevices() noexcept;
