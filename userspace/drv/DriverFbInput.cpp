#include "DriverPlatformRuntime.hpp"

/// @brief Compact `32 B` wire mirror of `struct fb_info` matching `libc/include/sys/fb.h`.
/// @satisfies VICTORIOS-CORE-003-05
struct FbInfoWire {
    /// @brief Visible horizontal resolution in pixels.
    uint32_t width { 0U };
    /// @brief Visible vertical resolution in pixels.
    uint32_t height { 0U };
    /// @brief Scanline pitch in bytes.
    uint32_t pitch { 0U };
    /// @brief Colour depth in bits per pixel.
    uint32_t bpp { 0U };
    /// @brief Pixel channel ordering (`0` none, `1` `RGBX32`, `2` `BGRX32`).
    uint32_t pixelFormat { 0U };
    /// @brief Reserved alignment padding kept zero.
    uint32_t reserved { 0U };
    /// @brief Total framebuffer aperture byte span.
    uint64_t sizeBytes { 0ULL };
};

static_assert(sizeof(FbInfoWire) == 32U, "FbInfoWire must match struct fb_info layout");

/// @brief Query monotonic ticks for stamping raw `/dev/input0` event records.
/// @return Non-negative tick count, or zero when unavailable.
/// @satisfies VICTORIOS-CORE-003-12
static uint64_t sampleInputTicks() noexcept
{
    const int64_t ticks = victorios::user::sysGetTicks();
    return ticks > 0LL ? static_cast<uint64_t>(ticks) : 0ULL;
}

/// @brief Record one raw Set 1 keyboard make or break byte into `ctx.inputQueue`.
/// @param ctx Active driver server context.
/// @param data Raw scancode byte from port `0x60`.
/// @param ticks Monotonic tick timestamp.
/// @satisfies VICTORIOS-CORE-003-12
static void recordRawKeyScancode(DriverContext& ctx, uint8_t data, uint64_t ticks) noexcept
{
    if (data == 0xE0U) {
        ctx.rawExtPrefix = true;
        return;
    }
    if (data == 0xE1U)
        return;
    const uint32_t byteVal = static_cast<uint32_t>(data);
    const bool isBreak     = (byteVal & 0x80U) != 0U;
    uint16_t code          = static_cast<uint16_t>(byteVal & 0x7FU);
    if (ctx.rawExtPrefix) {
        code = static_cast<uint16_t>(
            static_cast<uint32_t>(code) | static_cast<uint32_t>(victorios::hal::kKeyExtendedBit));
        ctx.rawExtPrefix = false;
    }
    const victorios::hal::InputEvent ev {
        .timestampTicks = ticks,
        .type           = static_cast<uint16_t>(victorios::hal::InputEventType::Key),
        .code           = code,
        .value          = isBreak ? victorios::hal::kKeyRelease : victorios::hal::kKeyPress,
    };
    ctx.inputQueue.push(ev);
}

/// @brief Drain all pending decoded auxiliary mouse events into `ctx.inputQueue`.
/// @param ctx Active driver server context.
/// @satisfies VICTORIOS-CORE-003-12
static void drainMouseEvents(DriverContext& ctx) noexcept
{
    victorios::hal::InputEvent ev {};
    for (uint32_t i = 0U; (i < victorios::hal::kPs2MouseEventRingCap) && ctx.mouse.tryPopEvent(ev); ++i)
        ctx.inputQueue.push(ev);
}

/// @brief Poll `i8042` status/data ports and route bytes to keyboard and mouse decoders.
/// @satisfies VICTORIOS-CORE-003-08
void pollInputHardware(DriverContext& ctx) noexcept
{
    const uint64_t ticks = sampleInputTicks();
    for (uint32_t i = 0U; i < victorios::hal::kPs2MaxPollBurst; ++i) {
        const uint32_t status = static_cast<uint32_t>(Ring3Ps2PortIo::readByte(victorios::hal::kPs2StatusPort));
        if ((status & static_cast<uint32_t>(victorios::hal::kPs2StatusOutputFull)) == 0U)
            break;
        const uint8_t data = Ring3Ps2PortIo::readByte(victorios::hal::kPs2DataPort);
        if ((status & static_cast<uint32_t>(victorios::hal::kPs2StatusAuxData)) != 0U) {
            ctx.mouse.feedAuxByte(data, ticks);
            drainMouseEvents(ctx);
        } else {
            recordRawKeyScancode(ctx, data, ticks);
            ctx.keyboard.feedScancode(data);
        }
    }
    pollPlatformIrqsAndUsbHid(ctx);
}

/// @brief Handle `DriverOp::FbGetInfo` writing geometry metadata into `ctx.sharedBuf->data`.
/// @satisfies VICTORIOS-CORE-003-08
void handleFbGetInfo(const DriverContext& ctx, victorios::ipc::IpcMessage& rep) noexcept
{
    if (!ctx.fbInfo.isPresent() || !ctx.fbConsole.isActive()) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoDev);
        return;
    }
    const bool isRgb = (ctx.fbInfo.pixelFormat == victorios::boot::FramebufferPixelFormat::Rgbx32);
    const FbInfoWire wire {
        .width       = ctx.fbInfo.width,
        .height      = ctx.fbInfo.height,
        .pitch       = ctx.fbInfo.pixelsPerScanLine * 4U,
        .bpp         = 32U,
        .pixelFormat = isRgb ? 1U : 2U,
        .reserved    = 0U,
        .sizeBytes   = ctx.fbInfo.sizeBytes,
    };
    __builtin_memcpy(ctx.sharedBuf->data, &wire, sizeof(wire));
    rep.regs[0] = 0ULL;
    rep.regs[1] = ctx.fbInfo.sizeBytes;
    rep.regs[2] = ctx.graphicsModeActive ? 1ULL : 0ULL;
}

/// @brief Handle `DriverOp::FbSetMode` switching between `VT100` text and graphics ownership.
/// @satisfies VICTORIOS-CORE-003-08
uint64_t handleFbSetMode(DriverContext& ctx, uint64_t modeArg) noexcept
{
    if (!ctx.fbInfo.isPresent() || !ctx.fbConsole.isActive())
        return static_cast<uint64_t>(victorios::abi::kErrNoDev);
    if (modeArg == 0ULL) {
        if (ctx.graphicsModeActive) {
            ctx.graphicsModeActive = false;
            ctx.terminal.redrawAll();
        }
        return 0ULL;
    }
    if (modeArg == 1ULL) {
        ctx.graphicsModeActive = true;
        ctx.overlayActive      = false;
        ctx.terminal.setBlitEnabled(false);
        return 0ULL;
    }
    return static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Handle `DriverOp::FbGetMapCap` delegating the framebuffer `MemoryFrame` capability.
/// @satisfies VICTORIOS-CORE-003-05
void handleFbGetMapCap(
    DriverContext& ctx, const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep) noexcept
{
    if (!ctx.fbInfo.isPresent() || !ctx.fbConsole.isActive()) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoDev);
        return;
    }
    const bool writable    = (req.regs[0] != 0ULL);
    const uint32_t recvCap = static_cast<uint32_t>(req.regs[1]);
    if (recvCap == victorios::ipc::kInvalidCapSlot) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
    (void)victorios::user::sysCapRevoke(kDrvFbScratchCapSlot);
    const uint32_t rwRights
        = writable ? (victorios::ipc::kRightRead | victorios::ipc::kRightWrite) : victorios::ipc::kRightRead;
    const uint32_t mintRights = rwRights | victorios::ipc::kRightGrant;
    if (victorios::user::sysCapMint(kDrvFbMmioCapSlot, kDrvFbScratchCapSlot, mintRights, 0ULL) != 0LL) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoMem);
        return;
    }
    ctx.graphicsModeActive = true;
    ctx.overlayActive      = false;
    ctx.terminal.setBlitEnabled(false);
    rep.regs[0]         = 0ULL;
    rep.regs[1]         = ctx.fbInfo.sizeBytes;
    rep.transferCapSlot = kDrvFbScratchCapSlot;
    rep.recvCapSlot     = recvCap;
}

/// @brief Handle `DriverOp::FbRelease` restoring `VT100` blitting and redrawing the shadow grid.
/// @satisfies VICTORIOS-CORE-003-05
uint64_t handleFbRelease(DriverContext& ctx) noexcept
{
    if (ctx.graphicsModeActive) {
        ctx.graphicsModeActive = false;
        if (ctx.fbConsole.isActive())
            ctx.terminal.redrawAll();
    }
    return 0ULL;
}

/// @brief Handle `DriverOp::InputRead` draining queued `16 B` raw input events into `ctx.sharedBuf->data`.
/// @satisfies VICTORIOS-CORE-003-05
uint64_t handleInputRead(DriverContext& ctx, uint64_t requested) noexcept
{
    pollInputHardware(ctx);
    const size_t limit
        = requested < victorios::ipc::kIpcDataMax ? static_cast<size_t>(requested) : victorios::ipc::kIpcDataMax;
    const size_t maxEvents = limit / sizeof(victorios::hal::InputEvent);
    if (maxEvents == 0U)
        return static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
    size_t copied = 0U;
    victorios::hal::InputEvent ev {};
    while ((copied < maxEvents) && ctx.inputQueue.tryPop(ev)) {
        __builtin_memcpy(ctx.sharedBuf->data + (copied * sizeof(ev)), &ev, sizeof(ev));
        ++copied;
    }
    if (copied == 0U)
        return static_cast<uint64_t>(victorios::abi::kErrAgain);
    return static_cast<uint64_t>(copied * sizeof(ev));
}

/// @brief Handle `DriverOp::InputPoll` checking raw input queue readiness.
/// @satisfies VICTORIOS-CORE-003-08
uint64_t handleInputPoll(DriverContext& ctx) noexcept
{
    pollInputHardware(ctx);
    return ctx.inputQueue.isEmpty() ? 0ULL : 1ULL;
}
