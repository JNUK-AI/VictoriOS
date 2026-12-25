#include "SyscallStubs.hpp"
#include "victorios/abi/Syscall.hpp"
#include "victorios/hal/CmosRtc.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Ring-3 port IO adapter backed by kernel `IoPort` capability slot `4`.
struct Ring3RtcPortIo {
    /// @brief Capability slot inside `drv.elf` authorising Complementary Metal-Oxide-Semiconductor (`CMOS`) port
    /// access.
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
        return static_cast<unsigned char>(
            rc >= 0LL ? static_cast<uint8_t>(static_cast<unsigned long long>(rc) & 0xFFLLU) : 0U);
    }
};

static_assert(victorios::hal::PortIoDevice<Ring3RtcPortIo>, "Ring3RtcPortIo must satisfy PortIoDevice");

/// @brief Runtime resources mapped by the Ring-3 device driver server.
struct DriverContext {
    /// @brief Shared `IPC` page between `vfs.elf` and `drv.elf`.
    victorios::ipc::SharedIpcBuffer* sharedBuf { nullptr };
    /// @brief Read-only Tape Archive (`TAR`) ramdisk base pointer.
    const uint8_t* ramdisk { nullptr };
    /// @brief Mapped byte size of the ramdisk image.
    uint64_t ramdiskBytes { 0ULL };
};

/// @brief Copy a bounded ramdisk slice into the shared `IPC` buffer.
/// @param ctx Mapped driver server context.
/// @param offset Starting byte offset inside the ramdisk.
/// @param requested Maximum byte count requested by the caller.
/// @return Actual byte count copied into `ctx.sharedBuf->data`.
static uint64_t handleRamdiskRead(const DriverContext& ctx, uint64_t offset, uint64_t requested) noexcept
{
    if (offset >= ctx.ramdiskBytes)
        return 0ULL;
    const uint64_t avail = ctx.ramdiskBytes - offset;
    uint64_t toCopy      = requested < avail ? requested : avail;
    if (toCopy > victorios::ipc::kIpcDataMax)
        toCopy = victorios::ipc::kIpcDataMax;
    for (uint64_t i = 0ULL; i < toCopy; ++i)
        ctx.sharedBuf->data[i] = ctx.ramdisk[offset + i];
    return toCopy;
}

/// @brief Read the hardware `CMOS` `RTC` and store the date-time record in `sharedBuf`.
/// @param sharedBuf Shared `IPC` page receiving serialised `RtcDateTime` bytes.
/// @param rep Reply message populated with status and epoch seconds.
static void handleRtcRead(victorios::ipc::SharedIpcBuffer& sharedBuf, victorios::ipc::IpcMessage& rep) noexcept
{
    victorios::hal::RtcDateTime dt { };
    int64_t epoch = 0LL;
    if (!victorios::hal::CmosRtc<Ring3RtcPortIo>::readDateTime(dt)
        || !victorios::hal::dateTimeToEpochSeconds(dt, epoch)) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrIo);
        return;
    }
    const uint8_t* src = static_cast<const uint8_t*>(static_cast<const void*>(&dt));
    for (size_t i = 0U; i < sizeof(dt); ++i)
        sharedBuf.data[i] = src[i];
    rep.regs[0] = 0ULL;
    rep.regs[1] = static_cast<uint64_t>(epoch);
}

/// @brief Deserialise a date-time record from `sharedBuf` and programme the hardware `RTC`.
/// @param sharedBuf Shared `IPC` page holding serialised `RtcDateTime` bytes.
/// @return Zero on success, or a negative error code cast to `uint64_t`.
static uint64_t handleRtcWrite(const victorios::ipc::SharedIpcBuffer& sharedBuf) noexcept
{
    victorios::hal::RtcDateTime dt { };
    uint8_t* dst = static_cast<uint8_t*>(static_cast<void*>(&dt));
    for (size_t i = 0U; i < sizeof(dt); ++i)
        dst[i] = sharedBuf.data[i];
    if (!victorios::hal::isValidDateTime(dt))
        return static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
    return victorios::hal::CmosRtc<Ring3RtcPortIo>::writeDateTime(dt) ? 0ULL
                                                                      : static_cast<uint64_t>(victorios::abi::kErrIo);
}

/// @brief Write a bounded console slice from `sharedBuf.data` to the debug console.
/// @param sharedBuf Shared `IPC` page carrying console output bytes.
/// @param requested Maximum byte count requested by the caller.
/// @return Byte count written, or a negative error code cast to `uint64_t`.
static uint64_t handleConsoleWrite(const victorios::ipc::SharedIpcBuffer& sharedBuf, uint64_t requested) noexcept
{
    const size_t limit
        = requested < victorios::ipc::kIpcDataMax ? static_cast<size_t>(requested) : victorios::ipc::kIpcDataMax;
    if (limit == 0U)
        return 0ULL;
    const char* text = static_cast<const char*>(static_cast<const void*>(sharedBuf.data));
    return static_cast<uint64_t>(victorios::user::sysWriteDebug(text, limit));
}

/// @brief Read a bounded console slice from hardware into `ctx.sharedBuf->data`.
/// @param ctx Mapped driver server context.
/// @param requested Maximum byte count requested by the caller.
/// @return Byte count read, or a negative error code cast to `uint64_t`.
static uint64_t handleConsoleRead(const DriverContext& ctx, uint64_t requested) noexcept
{
    const size_t limit
        = requested < victorios::ipc::kIpcDataMax ? static_cast<size_t>(requested) : victorios::ipc::kIpcDataMax;
    if (limit == 0U)
        return 0ULL;
    char* out = static_cast<char*>(static_cast<void*>(ctx.sharedBuf->data));
    return static_cast<uint64_t>(victorios::user::sysReadConsole(out, limit));
}

/// @brief Dispatch one device driver `IPC` request and produce the reply payload.
/// @param ctx Mapped driver server context.
/// @param req Incoming `IPC` request message.
/// @return Reply message to return to the caller.
static victorios::ipc::IpcMessage dispatchDriverRequest(
    const DriverContext& ctx, const victorios::ipc::IpcMessage& req) noexcept
{
    using victorios::ipc::DriverOp;

    victorios::ipc::IpcMessage rep { };
    rep.label = req.label;

    switch (static_cast<DriverOp>(req.label)) {
    case DriverOp::ConsoleWrite:
        rep.regs[0] = handleConsoleWrite(*ctx.sharedBuf, req.regs[0]);
        break;
    case DriverOp::RamdiskSize:
        rep.regs[0] = ctx.ramdiskBytes;
        break;
    case DriverOp::RamdiskRead:
        rep.regs[0] = handleRamdiskRead(ctx, req.regs[0], req.regs[1]);
        break;
    case DriverOp::ConsoleRead:
        rep.regs[0] = handleConsoleRead(ctx, req.regs[0]);
        break;
    case DriverOp::RtcRead:
        handleRtcRead(*ctx.sharedBuf, rep);
        break;
    case DriverOp::RtcWrite:
        rep.regs[0] = handleRtcWrite(*ctx.sharedBuf);
        break;
    // misra-cpp23-exempt: MISRA-M23-026 (std-byteswap-unreachable) - case terminates explicitly
    case DriverOp::Shutdown:
        rep.regs[0] = 0ULL;
        (void)victorios::user::sysIpcReply(&rep);
        victorios::user::sysExit(0LL);
    default:
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoSys);
        break;
    }
    return rep;
}

/// @brief Ring-3 entry point for the device driver server (drv.elf).
extern "C" __attribute__((no_stack_protector)) [[noreturn]] void driverServerEntry()
{
    victorios::user::initServerStackGuard();

    if ((victorios::user::sysMapFrame(2U, victorios::ipc::kVfsDrvBufAddr, true) != 0LL)
        || (victorios::user::sysMapFrame(3U, victorios::ipc::kDrvRamdiskAddr, false) != 0LL)) {
        victorios::user::sysExit(1LL);
    }

    const int64_t queriedBytes = victorios::user::sysQueryFrameSize(3U);
    DriverContext ctx { };
    ctx.sharedBuf
        = __builtin_bit_cast(victorios::ipc::SharedIpcBuffer*, static_cast<uintptr_t>(victorios::ipc::kVfsDrvBufAddr));
    ctx.ramdisk      = __builtin_bit_cast(const uint8_t*, static_cast<uintptr_t>(victorios::ipc::kDrvRamdiskAddr));
    ctx.ramdiskBytes = queriedBytes > 0LL ? static_cast<uint64_t>(queriedBytes) : 4096ULL;

    bool hasPendingReply = false;
    victorios::ipc::IpcMessage pendingRep { };
    for (;;) {
        victorios::ipc::IpcMessage req { };
        const int64_t rc = hasPendingReply ? victorios::user::sysIpcReplyRecvFast(1U, &pendingRep, &req)
                                           : victorios::user::sysIpcReceive(1U, &req);
        if (rc != 0LL)
            victorios::user::sysExit(2LL);

        pendingRep      = dispatchDriverRequest(ctx, req);
        hasPendingReply = true;
    }
}
