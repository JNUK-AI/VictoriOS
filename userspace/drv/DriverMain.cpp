#include "SyscallStubs.hpp"
#include "victorios/abi/Syscall.hpp"
#include "victorios/hal/CmosRtc.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Ring-3 port IO adapter backed by kernel `IoPort` capability slot `4`.
struct Ring3RtcPortIo {
    /// @brief Capability slot inside `drv.elf` authorising Complementary Metal-Oxide-Semiconductor (`CMOS`) port access.
    static inline constexpr uint32_t kRtcCapSlot = 4U;

    /// @brief Write one byte to an authorised CMOS Real-Time Clock (`RTC`) port.
    /// @param port Target 16-bit IO port number.
    /// @param value Byte value to emit on the port.
    static void writeByte(uint16_t port, uint8_t value) noexcept
    {
        (void)victorios::user::sysPortWriteByte(kRtcCapSlot, port, value);
    }

    /// @brief Read one byte from an authorised CMOS RTC port.
    /// @param port Target 16-bit IO port number.
    /// @return Byte value read from hardware, or zero on capability error.
    static uint8_t readByte(uint16_t port) noexcept
    {
        const int64_t rc = victorios::user::sysPortReadByte(kRtcCapSlot, port);
        return rc >= 0LL ? static_cast<uint8_t>(rc & 0xFFLL) : 0U;
    }
};

static_assert(victorios::hal::PortIoDevice<Ring3RtcPortIo>, "Ring3RtcPortIo must satisfy PortIoDevice");

/// @brief Ring-3 entry point for the device driver server (drv.elf).
extern "C" __attribute__((no_stack_protector)) [[noreturn]] void driverServerEntry()
{
    using namespace victorios::abi;
    using namespace victorios::ipc;
    using namespace victorios::user;

    initServerStackGuard();

    if (sysMapFrame(2U, kVfsDrvBufAddr, true) != 0LL
        || sysMapFrame(3U, kDrvRamdiskAddr, false) != 0LL) {
        sysExit(1LL);
    }

    const int64_t queriedBytes = sysQueryFrameSize(3U);
    const uint64_t ramdiskBytes = queriedBytes > 0LL
        ? static_cast<uint64_t>(queriedBytes)
        : 4096ULL;

    auto* sharedBuf = reinterpret_cast<SharedIpcBuffer*>(static_cast<uintptr_t>(kVfsDrvBufAddr));
    const auto* ramdisk = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(kDrvRamdiskAddr));

    bool hasPendingReply = false;
    IpcMessage pendingRep { };
    for (;;) {
        IpcMessage req { };
        if (hasPendingReply) {
            if (sysIpcReplyRecvFast(1U, &pendingRep, &req) != 0LL)
                sysExit(2LL);
        } else {
            if (sysIpcReceive(1U, &req) != 0LL)
                sysExit(2LL);
        }

        IpcMessage rep { };
        rep.label = req.label;

        switch (static_cast<DriverOp>(req.label)) {
        case DriverOp::ConsoleWrite: {
            const size_t len = req.regs[0] < kIpcDataMax
                ? static_cast<size_t>(req.regs[0])
                : kIpcDataMax;
            const int64_t written = len > 0U
                ? sysWriteDebug(reinterpret_cast<const char*>(sharedBuf->data), len)
                : 0LL;
            rep.regs[0] = static_cast<uint64_t>(written);
            break;
        }
        case DriverOp::RamdiskSize: {
            rep.regs[0] = ramdiskBytes;
            break;
        }
        case DriverOp::RamdiskRead: {
            const uint64_t offset = req.regs[0];
            if (offset >= ramdiskBytes) {
                rep.regs[0] = 0ULL;
                break;
            }
            const uint64_t avail = ramdiskBytes - offset;
            uint64_t toCopy = req.regs[1] < avail ? req.regs[1] : avail;
            if (toCopy > kIpcDataMax)
                toCopy = kIpcDataMax;
            for (uint64_t i = 0ULL; i < toCopy; ++i)
                sharedBuf->data[i] = ramdisk[offset + i];
            rep.regs[0] = toCopy;
            break;
        }
        case DriverOp::ConsoleRead: {
            const size_t maxBytes = req.regs[0] < kIpcDataMax
                ? static_cast<size_t>(req.regs[0])
                : kIpcDataMax;
            const int64_t got = maxBytes > 0U
                ? sysReadConsole(reinterpret_cast<char*>(sharedBuf->data), maxBytes)
                : 0LL;
            rep.regs[0] = static_cast<uint64_t>(got);
            break;
        }
        case DriverOp::RtcRead: {
            victorios::hal::RtcDateTime dt { };
            int64_t epoch = 0LL;
            if (!victorios::hal::CmosRtc<Ring3RtcPortIo>::readDateTime(dt)
                || !victorios::hal::dateTimeToEpochSeconds(dt, epoch)) {
                rep.regs[0] = static_cast<uint64_t>(kErrIo);
                break;
            }
            const auto* src = reinterpret_cast<const uint8_t*>(&dt);
            for (size_t i = 0U; i < sizeof(dt); ++i)
                sharedBuf->data[i] = src[i];
            rep.regs[0] = 0ULL;
            rep.regs[1] = static_cast<uint64_t>(epoch);
            break;
        }
        case DriverOp::RtcWrite: {
            victorios::hal::RtcDateTime dt { };
            auto* dst = reinterpret_cast<uint8_t*>(&dt);
            for (size_t i = 0U; i < sizeof(dt); ++i)
                dst[i] = sharedBuf->data[i];
            if (!victorios::hal::isValidDateTime(dt)) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            rep.regs[0] = victorios::hal::CmosRtc<Ring3RtcPortIo>::writeDateTime(dt)
                ? 0ULL
                : static_cast<uint64_t>(kErrIo);
            break;
        }
        case DriverOp::Shutdown: {
            rep.regs[0] = 0ULL;
            (void)sysIpcReply(&rep);
            sysExit(0LL);
        }
        default: {
            rep.regs[0] = static_cast<uint64_t>(kErrNoSys);
            break;
        }
        }

        pendingRep = rep;
        hasPendingReply = true;
    }
}
