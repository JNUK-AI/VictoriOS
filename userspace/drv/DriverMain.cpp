#include "DriverPlatformRuntime.hpp"

/// @brief Return the singleton static driver server context stored in `.bss`.
/// @return Mutable reference to the driver server context.
/// @satisfies VICTORIOS-SRV-DRV-001-05
DriverContext& drvContext() noexcept
{
    static DriverContext ctx {};
    return ctx;
}

/// @brief Write a string slice to `COM1` in bounded `kMaxDebugWriteBytes` chunks.
/// @param text Output slice to emit over serial.
/// @satisfies VICTORIOS-SRV-DRV-001-01
static void writeSerialChunked(victorios::types::StringView text) noexcept
{
    size_t off = 0U;
    while (off < text.size()) {
        const size_t rem   = text.size() - off;
        const size_t chunk = rem < victorios::abi::kMaxDebugWriteBytes ? rem : victorios::abi::kMaxDebugWriteBytes;
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification or hardware register write
        (void)victorios::user::sysWriteDebug(text.data() + off, chunk);
        off += chunk;
    }
}

/// @brief Mirror console output to `COM1` serial and the `VT100` framebuffer terminal.
/// @param ctx Mapped driver server context.
/// @param text Output text slice.
/// @satisfies VICTORIOS-VTY-004-01
static void writeConsoleBoth(DriverContext& ctx, victorios::types::StringView text) noexcept
{
    if (text.empty())
        return;
    writeSerialChunked(text);
    if (ctx.fbConsole.isActive()) {
        ctx.terminal.setBlitEnabled(!ctx.overlayActive && !ctx.graphicsModeActive);
        ctx.terminal.write(text);
    }
}

/// @brief Append a literal C string into a bounded character buffer.
/// @param dst Destination buffer.
/// @param cap Capacity of `dst` including null terminator.
/// @param len Current length updated in place.
/// @param src Null-terminated source string.
/// @satisfies VICTORIOS-SRV-DRV-001-01
static void appendText(char* dst, size_t cap, size_t& len, const char* src) noexcept
{
    if ((dst == nullptr) || (src == nullptr) || (cap == 0U))
        return;
    for (size_t i = 0U; (src[i] != '\0') && (len + 1U < cap); ++i)
        dst[len++] = src[i];
    dst[len] = '\0';
}

/// @brief Append an unsigned decimal integer into a bounded character buffer.
/// @param dst Destination buffer.
/// @param cap Capacity of `dst` including null terminator.
/// @param len Current length updated in place.
/// @param value Unsigned integer to format.
/// @satisfies VICTORIOS-SRV-DRV-001-01
static void appendU64(char* dst, size_t cap, size_t& len, uint64_t value) noexcept
{
    char rev[24] {};
    size_t n = 0U;
    if (value == 0ULL) {
        rev[n++] = '0';
    } else {
        uint64_t cur = value;
        while ((cur > 0ULL) && (n < sizeof(rev))) {
            rev[n++] = static_cast<char>(static_cast<uint64_t>('0') + (cur % 10ULL));
            cur /= 10ULL;
        }
    }
    while ((n > 0U) && (len + 1U < cap))
        dst[len++] = rev[--n];
    if (len < cap)
        dst[len] = '\0';
}

/// @brief Append a two-digit zero-padded decimal field into a bounded buffer.
/// @param dst Destination buffer.
/// @param cap Capacity of `dst`.
/// @param len Current length updated in place.
/// @param val Field value in `0..99`.
/// @satisfies VICTORIOS-SRV-DRV-001-01
static void appendTwoDigits(char* dst, size_t cap, size_t& len, uint32_t val) noexcept
{
    if (len + 2U >= cap)
        return;
    const uint32_t clamped = val % 100U;
    dst[len++]             = static_cast<char>(static_cast<uint32_t>('0') + (clamped / 10U));
    dst[len++]             = static_cast<char>(static_cast<uint32_t>('0') + (clamped % 10U));
    dst[len]               = '\0';
}

/// @brief Draw one diagnostics line directly onto the framebuffer without touching shadow cells.
/// @param fb Active framebuffer console.
/// @param row Target character row.
/// @param text ASCII text line.
/// @param fg Pre-packed foreground colour.
/// @param bg Pre-packed background colour.
/// @satisfies VICTORIOS-SRV-DRV-001-01
static void drawOverlayLine(
    victorios::hal::FramebufferConsole& fb, uint32_t row, const char* text, uint32_t fg, uint32_t bg) noexcept
{
    size_t n = 0U;
    while ((n < 120U) && (text[n] != '\0'))
        ++n;
    fb.drawDirectText(2U, row, victorios::types::StringView(text, n), fg, bg);
}

/// @brief Render live `CMOS` `RTC` and geometry lines inside Bosun's Instant Diagnostics overlay.
/// @param ctx Active driver server context.
/// @param fg Pre-packed foreground pixel.
/// @param bg Pre-packed background pixel.
/// @satisfies VICTORIOS-SRV-DRV-001-01
static void renderDiagnosticsBody(DriverContext& ctx, uint32_t fg, uint32_t bg) noexcept
{
    char line[128] {};
    size_t len = 0U;
    victorios::hal::RtcDateTime dt {};
    if (victorios::hal::CmosRtc<Ring3RtcPortIo>::readDateTime(dt)) {
        appendText(line, sizeof(line), len, "RTC Clock (UTC):   ");
        appendU64(line, sizeof(line), len, dt.year);
        appendText(line, sizeof(line), len, "-");
        appendTwoDigits(line, sizeof(line), len, dt.month);
        appendText(line, sizeof(line), len, "-");
        appendTwoDigits(line, sizeof(line), len, dt.day);
        appendText(line, sizeof(line), len, " ");
        appendTwoDigits(line, sizeof(line), len, dt.hour);
        appendText(line, sizeof(line), len, ":");
        appendTwoDigits(line, sizeof(line), len, dt.minute);
        appendText(line, sizeof(line), len, ":");
        appendTwoDigits(line, sizeof(line), len, dt.second);
        appendText(line, sizeof(line), len, " UTC");
    } else {
        appendText(line, sizeof(line), len, "RTC Clock (UTC):   unavailable");
    }
    drawOverlayLine(ctx.fbConsole, 4U, line, fg, bg);

    len = 0U;
    appendText(line, sizeof(line), len, "Framebuffer:       ");
    appendU64(line, sizeof(line), len, ctx.fbInfo.width);
    appendText(line, sizeof(line), len, "x");
    appendU64(line, sizeof(line), len, ctx.fbInfo.height);
    const bool isRgb = (ctx.fbInfo.pixelFormat == victorios::boot::FramebufferPixelFormat::Rgbx32);
    appendText(line, sizeof(line), len, isRgb ? " RGBX32  pitch=" : " BGRX32  pitch=");
    appendU64(line, sizeof(line), len, ctx.fbInfo.pixelsPerScanLine);
    drawOverlayLine(ctx.fbConsole, 6U, line, fg, bg);

    len = 0U;
    appendText(line, sizeof(line), len, "VTY Grid:          ");
    appendU64(line, sizeof(line), len, ctx.fbConsole.cols());
    appendText(line, sizeof(line), len, " cols x ");
    appendU64(line, sizeof(line), len, ctx.fbConsole.rows());
    appendText(line, sizeof(line), len, " rows  (COM1 mirror: ACTIVE)");
    drawOverlayLine(ctx.fbConsole, 7U, line, fg, bg);

    len = 0U;
    appendText(line, sizeof(line), len, "Line Mode:         ");
    appendText(line, sizeof(line), len, ctx.rawMode ? "RAW" : "CANONICAL");
    appendText(line, sizeof(line), len, "  (UK ISO Set 1 PS/2)");
    drawOverlayLine(ctx.fbConsole, 8U, line, fg, bg);
}

/// @brief Render Bosun's Instant Diagnostics overlay without modifying the `VT100` shadow grid.
/// @param ctx Active driver server context.
/// @satisfies VICTORIOS-VTY-004-01
static void renderBosunDiagnostics(DriverContext& ctx) noexcept
{
    if (!ctx.fbConsole.isActive() || ctx.graphicsModeActive)
        return;
    ctx.overlayActive = true;
    ++ctx.overlayCount;
    ctx.terminal.setBlitEnabled(false);

    const victorios::hal::PixelOrder order = ctx.fbConsole.order();
    const uint32_t bg                      = victorios::hal::packPixelColor(0x0BU, 0x16U, 0x2AU, order);
    const uint32_t gold                    = victorios::hal::packPixelColor(0xF4U, 0xD0U, 0x5CU, order);
    const uint32_t white                   = victorios::hal::packPixelColor(0xE8U, 0xEEU, 0xF8U, order);
    const uint32_t cyan                    = victorios::hal::packPixelColor(0x68U, 0xDCU, 0xF0U, order);

    ctx.fbConsole.clear(bg);
    drawOverlayLine(ctx.fbConsole, 1U, "=== VICTORIOS :: BOSUN'S INSTANT DIAGNOSTICS (HMS VICTORY) ===", gold, bg);
    drawOverlayLine(ctx.fbConsole, 2U, "Copilot Key Triggered - Shell Shadow Buffer Preserved", cyan, bg);
    renderDiagnosticsBody(ctx, white, bg);

    char line[128] {};
    size_t len = 0U;
    appendText(line, sizeof(line), len, "PS/2 Scancodes:    ");
    appendU64(line, sizeof(line), len, ctx.keyboard.scancodeCount());
    appendText(line, sizeof(line), len, "   Keys: ");
    appendU64(line, sizeof(line), len, ctx.keyboard.keyCount());
    drawOverlayLine(ctx.fbConsole, 10U, line, white, bg);

    len = 0U;
    appendText(line, sizeof(line), len, "Copilot Count:     ");
    appendU64(line, sizeof(line), len, ctx.overlayCount);
    appendText(line, sizeof(line), len, "   COM1 RX Bytes: ");
    appendU64(line, sizeof(line), len, ctx.com1Bytes);
    drawOverlayLine(ctx.fbConsole, 11U, line, white, bg);

    drawOverlayLine(ctx.fbConsole, 14U, "Press Copilot, Cmd, or Escape to return to shell.", gold, bg);
}

/// @brief Dismiss Bosun's Instant Diagnostics overlay and redraw the untouched shell screen.
/// @param ctx Active driver server context.
/// @satisfies VICTORIOS-SRV-DRV-001-01
static void dismissBosunDiagnostics(DriverContext& ctx) noexcept
{
    ctx.overlayActive = false;
    if (!ctx.graphicsModeActive)
        ctx.terminal.redrawAll();
}

/// @brief Push one byte into the merged raw-mode ring buffer.
/// @param ctx Active driver server context.
/// @param ch Input byte to store.
/// @satisfies VICTORIOS-SRV-DRV-001-01
static void enqueueRawByte(DriverContext& ctx, char ch) noexcept
{
    if (ctx.rawCount >= sizeof(ctx.rawBuf))
        return;
    ctx.rawBuf[ctx.rawTail] = ch;
    ctx.rawTail             = (ctx.rawTail + 1U) % sizeof(ctx.rawBuf);
    ++ctx.rawCount;
}

/// @brief Process one canonical-mode input character with echo to serial and framebuffer.
/// @param ctx Active driver server context.
/// @param norm Normalised ASCII input character.
/// @satisfies VICTORIOS-SRV-DRV-001-01
static void processCanonicalChar(DriverContext& ctx, char norm) noexcept
{
    const uint8_t u = static_cast<uint8_t>(norm);
    if (norm == '\n') {
        writeConsoleBoth(ctx, "\n");
        if (ctx.lineLen < sizeof(ctx.lineBuf))
            ctx.lineBuf[ctx.lineLen++] = '\n';
        ctx.lineReady = true;
    } else if ((u == 0x7FU) || (norm == '\b')) {
        if (ctx.lineLen > 0U) {
            --ctx.lineLen;
            writeConsoleBoth(ctx, "\b \b");
        }
    } else if (u == 0x04U) {
        if (ctx.lineLen == 0U)
            ctx.eofPending = true;
    } else if (u == 0x03U) {
        writeConsoleBoth(ctx, "^C\n");
        ctx.linePos    = 0U;
        ctx.lineBuf[0] = '\n';
        ctx.lineLen    = 1U;
        ctx.lineReady  = true;
    } else if (((u >= 0x20U) || (norm == '\t')) && (ctx.lineLen + 2U < sizeof(ctx.lineBuf))) {
        ctx.lineBuf[ctx.lineLen++] = norm;
        writeConsoleBoth(ctx, victorios::types::StringView(&norm, 1U));
    } else {
        return;
    }
}

/// @brief Process one input byte through raw queuing or canonical line editing.
/// @satisfies VICTORIOS-SRV-DRV-001-07
void processInputByte(DriverContext& ctx, char ch) noexcept
{
    if (ctx.overlayActive) {
        if (ch == '\x1b')
            dismissBosunDiagnostics(ctx);
        return;
    }
    const char norm = (ch == '\r') ? '\n' : ch;
    if (ctx.rawMode) {
        enqueueRawByte(ctx, norm);
        return;
    }
    processCanonicalChar(ctx, norm);
}

/// @brief Poll `PS/2` hardware and raw `COM1` serial input, handling Copilot overlay toggles.
/// @param ctx Active driver server context.
/// @satisfies VICTORIOS-VTY-004-01
static void pollMergedInputs(DriverContext& ctx) noexcept
{
    pollInputHardware(ctx);
    if ((ctx.keyboard.consumeCopilotEvent() || consumeUsbDiagEvent()) && ctx.fbConsole.isActive()
        && !ctx.graphicsModeActive) {
        if (ctx.overlayActive)
            dismissBosunDiagnostics(ctx);
        else
            renderBosunDiagnostics(ctx);
    }
    char ch = '\0';
    for (uint32_t i = 0U; (i < 64U) && ctx.keyboard.tryPop(ch); ++i)
        processInputByte(ctx, ch);
    char comChunk[32] {};
    const int64_t got = victorios::user::sysReadConsole(comChunk, sizeof(comChunk));
    if (got > 0LL) {
        ctx.com1Bytes += static_cast<uint64_t>(got);
        for (int64_t i = 0LL; i < got; ++i)
            processInputByte(ctx, comChunk[i]);
    }
}

/// @brief Copy a bounded ramdisk slice into the shared `IPC` buffer.
/// @param ctx Mapped driver server context.
/// @param offset Starting byte offset inside the ramdisk.
/// @param requested Maximum byte count requested by the caller.
/// @return Actual byte count copied into `ctx.sharedBuf->data`.
/// @satisfies VICTORIOS-VTY-004-01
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
/// @satisfies VICTORIOS-VTY-004-01
static void handleRtcRead(victorios::ipc::SharedIpcBuffer& sharedBuf, victorios::ipc::IpcMessage& rep) noexcept
{
    victorios::hal::RtcDateTime dt {};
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
/// @satisfies VICTORIOS-VTY-004-01
static uint64_t handleRtcWrite(const victorios::ipc::SharedIpcBuffer& sharedBuf) noexcept
{
    victorios::hal::RtcDateTime dt {};
    uint8_t* dst = static_cast<uint8_t*>(static_cast<void*>(&dt));
    for (size_t i = 0U; i < sizeof(dt); ++i)
        dst[i] = sharedBuf.data[i];
    if (!victorios::hal::isValidDateTime(dt))
        return static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
    return victorios::hal::CmosRtc<Ring3RtcPortIo>::writeDateTime(dt) ? 0ULL
                                                                      : static_cast<uint64_t>(victorios::abi::kErrIo);
}

/// @brief Write a bounded console slice from `sharedBuf.data` to serial and framebuffer `VTY`.
/// @param ctx Active driver server context.
/// @param requested Maximum byte count requested by the caller.
/// @return Byte count written.
/// @satisfies VICTORIOS-VTY-004-01
static uint64_t handleConsoleWrite(DriverContext& ctx, uint64_t requested) noexcept
{
    const size_t limit
        = requested < victorios::ipc::kIpcDataMax ? static_cast<size_t>(requested) : victorios::ipc::kIpcDataMax;
    if (limit == 0U)
        return 0ULL;
    const char* text = static_cast<const char*>(static_cast<const void*>(ctx.sharedBuf->data));
    writeConsoleBoth(ctx, victorios::types::StringView(text, limit));
    return static_cast<uint64_t>(limit);
}

/// @brief Drain up to `limit` queued raw-mode input bytes into `ctx.sharedBuf->data`.
/// @param ctx Active driver server context.
/// @param limit Maximum byte count requested by the caller.
/// @return Byte count copied, or `kErrAgain` when empty.
/// @satisfies VICTORIOS-SRV-DRV-001-07
static uint64_t readRawInputBytes(DriverContext& ctx, size_t limit) noexcept
{
    size_t n = 0U;
    while ((n < limit) && (ctx.rawCount > 0U)) {
        ctx.sharedBuf->data[n++] = static_cast<uint8_t>(ctx.rawBuf[ctx.rawHead]);
        ctx.rawHead              = (ctx.rawHead + 1U) % sizeof(ctx.rawBuf);
        --ctx.rawCount;
    }
    return n > 0U ? static_cast<uint64_t>(n) : static_cast<uint64_t>(victorios::abi::kErrAgain);
}

/// @brief Read merged `PS/2` and `COM1` input into `ctx.sharedBuf->data`.
/// @param ctx Mapped driver server context.
/// @param requested Maximum byte count requested by the caller.
/// @return Byte count read, `0` on `EOF`, or `kErrAgain` when idle in interactive mode.
/// @satisfies VICTORIOS-SRV-DRV-001-07
static uint64_t handleConsoleRead(DriverContext& ctx, uint64_t requested) noexcept
{
    const size_t limit
        = requested < victorios::ipc::kIpcDataMax ? static_cast<size_t>(requested) : victorios::ipc::kIpcDataMax;
    if (limit == 0U)
        return 0ULL;
    if (!ctx.interactiveMode) {
        char* out = static_cast<char*>(static_cast<void*>(ctx.sharedBuf->data));
        return static_cast<uint64_t>(victorios::user::sysReadConsole(out, limit));
    }
    pollMergedInputs(ctx);
    if (ctx.rawMode)
        return readRawInputBytes(ctx, limit);
    if (ctx.eofPending) {
        ctx.eofPending = false;
        return 0ULL;
    }
    if (!ctx.lineReady)
        return static_cast<uint64_t>(victorios::abi::kErrAgain);
    size_t n = 0U;
    while ((n < limit) && (ctx.linePos < ctx.lineLen))
        ctx.sharedBuf->data[n++] = static_cast<uint8_t>(ctx.lineBuf[ctx.linePos++]);
    if (ctx.linePos >= ctx.lineLen) {
        ctx.lineLen   = 0U;
        ctx.linePos   = 0U;
        ctx.lineReady = false;
    }
    return static_cast<uint64_t>(n);
}

/// @brief Handle `ConsolePoll` driver request.
/// @param ctx Active driver server context.
/// @return `1` when readable or `EOF` pending, `0` otherwise.
/// @satisfies VICTORIOS-SRV-DRV-001-07
static uint64_t handleConsolePoll(DriverContext& ctx) noexcept
{
    if (!ctx.interactiveMode)
        return 0ULL;
    pollMergedInputs(ctx);
    const bool ready = ctx.rawMode ? (ctx.rawCount > 0U) : (ctx.lineReady || ctx.eofPending);
    return ready ? 1ULL : 0ULL;
}

/// @brief Handle `ConsoleSetMode` driver request.
/// @param ctx Active driver server context.
/// @param modeArg `1` for canonical line mode, `0` for raw mode.
/// @return Always zero.
/// @satisfies VICTORIOS-SRV-DRV-001-05
static uint64_t handleConsoleSetMode(DriverContext& ctx, uint64_t modeArg) noexcept
{
    ctx.rawMode = (modeArg == 0ULL);
    if (!ctx.rawMode) {
        ctx.rawHead  = 0U;
        ctx.rawTail  = 0U;
        ctx.rawCount = 0U;
    }
    return 0ULL;
}

/// @brief Handle `ConsoleGetWinsize` driver request.
/// @param ctx Active driver server context.
/// @return Packed `(rows << 16) | cols` console dimensions.
/// @satisfies VICTORIOS-SRV-DRV-001-05
static uint64_t handleConsoleGetWinsize(const DriverContext& ctx) noexcept
{
    const uint32_t cols = ctx.fbConsole.isActive() ? ctx.fbConsole.cols() : 80U;
    const uint32_t rows = ctx.fbConsole.isActive() ? ctx.fbConsole.rows() : 24U;
    return (static_cast<uint64_t>(rows) << 16U) | static_cast<uint64_t>(cols);
}

/// @brief Dispatch framebuffer and raw input device requests for `drv.elf`.
/// @param ctx Mapped driver server context.
/// @param req Incoming `IPC` request message.
/// @param rep Outgoing `IPC` reply message.
/// @return True when handled as a framebuffer or input request.
/// @satisfies VICTORIOS-SRV-DRV-001-05
static bool dispatchFbInputRequest(
    DriverContext& ctx, const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep) noexcept
{
    using victorios::ipc::DriverOp;
    switch (static_cast<DriverOp>(req.label)) {
    case DriverOp::FbGetInfo:
        handleFbGetInfo(ctx, rep);
        return true;
    case DriverOp::FbSetMode:
        rep.regs[0] = handleFbSetMode(ctx, req.regs[0]);
        return true;
    case DriverOp::FbGetMapCap:
        handleFbGetMapCap(ctx, req, rep);
        return true;
    case DriverOp::FbRelease:
        rep.regs[0] = handleFbRelease(ctx);
        return true;
    case DriverOp::InputRead:
        rep.regs[0] = handleInputRead(ctx, req.regs[0]);
        return true;
    case DriverOp::InputPoll:
        rep.regs[0] = handleInputPoll(ctx);
        return true;
    default:
        return dispatchPlatformDriverOp(ctx, req, rep);
    }
}

/// @brief Dispatch one device driver `IPC` request and produce the reply payload.
/// @param ctx Mapped driver server context.
/// @param req Incoming `IPC` request message.
/// @return Reply message to return to the caller.
/// @satisfies VICTORIOS-VTY-004-01
static victorios::ipc::IpcMessage dispatchDriverRequest(
    DriverContext& ctx, const victorios::ipc::IpcMessage& req) noexcept
{
    using victorios::ipc::DriverOp;

    victorios::ipc::IpcMessage rep {};
    rep.label = req.label;
    if (dispatchFbInputRequest(ctx, req, rep))
        return rep;

    switch (static_cast<DriverOp>(req.label)) {
    case DriverOp::ConsoleWrite:
        rep.regs[0] = handleConsoleWrite(ctx, req.regs[0]);
        break;
    case DriverOp::RamdiskSize:
        rep.regs[0] = noteDrvRamdiskFetch(ctx);
        break;
    case DriverOp::RamdiskRead:
        rep.regs[0] = handleRamdiskRead(ctx, req.regs[0], req.regs[1]);
        break;
    case DriverOp::ConsoleRead:
        rep.regs[0] = handleConsoleRead(ctx, req.regs[0]);
        break;
    case DriverOp::ConsolePoll:
        rep.regs[0] = handleConsolePoll(ctx);
        break;
    case DriverOp::ConsoleSetMode:
        rep.regs[0] = handleConsoleSetMode(ctx, req.regs[0]);
        break;
    case DriverOp::ConsoleGetWinsize:
        rep.regs[0] = handleConsoleGetWinsize(ctx);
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
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification or hardware register write
        (void)victorios::user::sysIpcReply(&rep);
        victorios::user::sysExit(0LL);
    default:
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoSys);
        break;
    }
    return rep;
}

/// @brief Attempt to map optional `GOP` framebuffer metadata (slot 6) and aperture (slot 5).
/// @param ctx Active driver server context.
/// @satisfies VICTORIOS-SRV-DRV-001-05
static void initOptionalFramebuffer(DriverContext& ctx) noexcept
{
    if ((victorios::user::sysMapFrame(6U, victorios::ipc::kDrvFbInfoAddr, false) != 0LL)
        || (victorios::user::sysMapFrame(5U, victorios::ipc::kDrvFramebufferAddr, true) != 0LL)) {
        return;
    }
    const victorios::boot::FramebufferInfo* const mappedInfo = __builtin_bit_cast(
        const victorios::boot::FramebufferInfo*, static_cast<uintptr_t>(victorios::ipc::kDrvFbInfoAddr));
    const victorios::boot::FramebufferInfo info = *mappedInfo;
    if (!info.isValid() || !info.isPresent())
        return;
    const victorios::hal::PixelOrder order = (info.pixelFormat == victorios::boot::FramebufferPixelFormat::Rgbx32)
        ? victorios::hal::PixelOrder::Rgbx32
        : victorios::hal::PixelOrder::Bgrx32;
    const victorios::hal::FramebufferSurface surface {
        .pixels      = __builtin_bit_cast(uint32_t*, static_cast<uintptr_t>(victorios::ipc::kDrvFramebufferAddr)),
        .width       = info.width,
        .height      = info.height,
        .pitchPixels = info.pixelsPerScanLine,
        .order       = order,
    };
    if (!ctx.fbConsole.initialize(surface))
        return;
    ctx.fbInfo = info;
    ctx.terminal.initialize(&ctx.fbConsole);
    ctx.terminal.write("\x1b[1;33mVictoriOS (HMS Victory) Framebuffer VTY Ready\x1b[0m\n");
    ctx.terminal.write("UK ISO PS/2 + USB HID  |  Press Copilot or Cmd for Bosun's Diagnostics\n\n");
}

/// @brief Reply with optional capability revocation and wait for the next driver request with optional timeout.
/// @param hasPendingReply True when `pendingRep` holds a reply for the previous caller.
/// @param pendingRep Previous request reply message.
/// @param req Output next incoming request message.
/// @param timeoutTicks Idle receive deadline in ticks (`0` blocks indefinitely).
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-SRV-DRV-001-05
static int64_t replyAndReceiveDriver(bool hasPendingReply, const victorios::ipc::IpcMessage& pendingRep,
    victorios::ipc::IpcMessage& req, uint64_t timeoutTicks) noexcept
{
    if (!hasPendingReply)
        return victorios::user::sysIpcReceiveTimeout(1U, &req, timeoutTicks);
    if (pendingRep.transferCapSlot == victorios::ipc::kInvalidCapSlot)
        return victorios::user::sysIpcReplyRecvFast(1U, &pendingRep, &req, timeoutTicks);
    if (victorios::user::sysIpcReply(&pendingRep) != 0LL)
        return victorios::abi::kErrIo;
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
    (void)victorios::user::sysCapRevoke(pendingRep.transferCapSlot);
    return victorios::user::sysIpcReceiveTimeout(1U, &req, timeoutTicks);
}

/// @brief Re-initialise optional framebuffer and `PS/2` mouse after `-EINTR` standby promotion.
/// @param ctx Active driver server context.
/// @satisfies VICTORIOS-SRV-DRV-001-05
static void reinitHardwareAfterPromote(DriverContext& ctx) noexcept
{
    ctx.promotedFromStandby = true;
    if (!ctx.fbConsole.isActive())
        initOptionalFramebuffer(ctx);
    if (ctx.interactiveMode || ctx.fbConsole.isActive()) {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - optional PS/2 mouse may be absent
        (void)ctx.mouse.initialize();
    }
    reinitPlatformDevicesAfterPromote();
}

/// @brief Refresh the kernel redundancy heartbeat and return the recommended idle receive timeout.
/// @return Receive timeout in scheduler ticks, or `0` when unmanaged.
/// @satisfies VICTORIOS-REDUND-003-02
static uint64_t refreshDriverHeartbeat() noexcept
{
    const int64_t wakeTicks = victorios::user::sysRedundancyHeartbeat();
    return wakeTicks > 0LL ? static_cast<uint64_t>(wakeTicks) : 0ULL;
}

/// @brief Return true when `buf` contains the null-terminated ASCII token `needle`.
/// @param buf Source buffer pointer.
/// @param len Valid byte length of `buf`.
/// @param needle Null-terminated ASCII literal to match.
/// @return True when `needle` appears within `[0, len)`.
/// @satisfies VICTORIOS-REDUND-004-09
static bool bufferContainsLiteral(const uint8_t* buf, size_t len, const char* needle) noexcept
{
    size_t nLen = 0U;
    while (needle[nLen] != '\0')
        ++nLen;
    if ((buf == nullptr) || (nLen == 0U) || (len < nLen))
        return false;
    for (size_t i = 0U; i + nLen <= len; ++i) {
        size_t j = 0U;
        while ((j < nLen) && (static_cast<char>(buf[i + j]) == needle[j]))
            ++j;
        if (j == nLen)
            return true;
    }
    return false;
}

/// @brief Parse optional watchdog stall fault-injection mode from `etc/edac_fault_inject`.
/// @param tarSpan Read-only ramdisk tar span.
/// @return `1` for idle stall, `2` for in-flight stall, or `0` when disabled.
/// @satisfies VICTORIOS-REDUND-004-09
static uint8_t parseDriverStallMode(victorios::types::Span<const uint8_t> tarSpan) noexcept
{
    victorios::fs::TarEntryView entry {};
    if (!victorios::fs::TarArchive::findEntry(tarSpan, "etc/edac_fault_inject", entry))
        return 0U;
    if (bufferContainsLiteral(entry.data.data(), entry.data.size(), "inflight_stall"))
        return 2U;
    if (bufferContainsLiteral(entry.data.data(), entry.data.size(), "idle_stall")
        || bufferContainsLiteral(entry.data.data(), entry.data.size(), "heartbeat_stall")) {
        return 1U;
    }
    return 0U;
}

/// @brief Return true when the incoming driver request arms a one-shot watchdog stall.
/// @param ctx Active driver server context.
/// @param req Incoming driver request message.
/// @return True when Primary `drv.elf` must stall for watchdog testing.
/// @satisfies VICTORIOS-REDUND-004-09
static bool shouldTriggerDriverStall(const DriverContext& ctx, const victorios::ipc::IpcMessage& req) noexcept
{
    if ((ctx.faultStallMode == 0U) || ctx.promotedFromStandby || ctx.stallTriggered)
        return false;
    if (static_cast<victorios::ipc::DriverOp>(req.label) != victorios::ipc::DriverOp::ConsoleWrite)
        return false;
    const size_t limit
        = req.regs[0] < victorios::ipc::kIpcDataMax ? static_cast<size_t>(req.regs[0]) : victorios::ipc::kIpcDataMax;
    return bufferContainsLiteral(ctx.sharedBuf->data, limit, "[LIVE-FAILOVER] probe trigger");
}

/// @brief Spin indefinitely to simulate a wedged Primary `drv.elf` replica.
/// @satisfies VICTORIOS-REDUND-004-09
[[noreturn]] static void spinForeverForStall() noexcept
{
    for (;;)
        asm volatile("pause");
}

/// @brief Re-initialise driver hardware after `-EINTR` or once promoted framebuffer caps appear.
/// @param ctx Active driver server context.
/// @param forcePromoted True when woken directly by `-EINTR`.
/// @satisfies VICTORIOS-REDUND-004-09
static void ensureDrvPromotedReady(DriverContext& ctx, bool forcePromoted) noexcept
{
    if (forcePromoted
        || (!ctx.promotedFromStandby && !ctx.fbConsole.isActive() && (victorios::user::sysQueryFrameSize(6U) > 0LL))) {
        reinitHardwareAfterPromote(ctx);
    }
}

/// @brief Run the driver server `IPC` dispatch loop with hybrid heartbeat wakeups.
/// @param ctx Active driver server context.
/// @satisfies VICTORIOS-SRV-DRV-001-05
[[noreturn]] static void runDriverLoop(DriverContext& ctx) noexcept
{
    uint64_t idleTimeoutTicks = refreshDriverHeartbeat();
    bool hasPendingReply      = false;
    victorios::ipc::IpcMessage pendingRep {};
    for (;;) {
        victorios::ipc::IpcMessage req {};
        const int64_t rc = replyAndReceiveDriver(hasPendingReply, pendingRep, req, idleTimeoutTicks);
        if ((rc == victorios::abi::kErrTimedOut) || (rc == victorios::abi::kErrIntr)) {
            hasPendingReply = false;
            ensureDrvPromotedReady(ctx, rc == victorios::abi::kErrIntr);
            if (rc == victorios::abi::kErrTimedOut)
                pollAllPlatformIrqSlots();
            idleTimeoutTicks = refreshDriverHeartbeat();
            continue;
        }
        if (rc != 0LL)
            victorios::user::sysExit(2LL);
        ensureDrvPromotedReady(ctx, false);
        const bool hitStall = shouldTriggerDriverStall(ctx, req);
        if (hitStall && (ctx.faultStallMode == 2U)) {
            ctx.stallTriggered = true;
            spinForeverForStall();
        }
        pendingRep      = dispatchDriverRequest(ctx, req);
        hasPendingReply = true;
        if (idleTimeoutTicks != 0ULL) {
            idleTimeoutTicks = refreshDriverHeartbeat();
        }
        if (hitStall && (ctx.faultStallMode == 1U)) {
            ctx.stallTriggered = true;
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - reply before intentional idle stall
            (void)victorios::user::sysIpcReply(&pendingRep);
            spinForeverForStall();
        }
    }
}

/// @brief Ring-3 entry point for the device driver server (`drv.elf`).
/// @satisfies VICTORIOS-SRV-DRV-001-05
extern "C" __attribute__((no_stack_protector)) [[noreturn]] void driverServerEntry()
{
    victorios::user::initServerStackGuard();

    if ((victorios::user::sysMapFrame(2U, victorios::ipc::kVfsDrvBufAddr, true) != 0LL)
        || (victorios::user::sysMapFrame(3U, victorios::ipc::kDrvRamdiskAddr, false) != 0LL)) {
        victorios::user::sysExit(1LL);
    }

    DriverContext& ctx         = drvContext();
    const int64_t queriedBytes = victorios::user::sysQueryFrameSize(3U);
    ctx.sharedBuf
        = __builtin_bit_cast(victorios::ipc::SharedIpcBuffer*, static_cast<uintptr_t>(victorios::ipc::kVfsDrvBufAddr));
    ctx.ramdisk      = __builtin_bit_cast(const uint8_t*, static_cast<uintptr_t>(victorios::ipc::kDrvRamdiskAddr));
    ctx.ramdiskBytes = queriedBytes > 0LL ? static_cast<uint64_t>(queriedBytes) : 4096ULL;

    victorios::fs::TarEntryView interactiveEntry {};
    const victorios::types::Span<const uint8_t> tarSpan(ctx.ramdisk, static_cast<size_t>(ctx.ramdiskBytes));
    ctx.interactiveMode = victorios::fs::TarArchive::findEntry(tarSpan, "etc/interactive", interactiveEntry);
    ctx.faultStallMode  = parseDriverStallMode(tarSpan);
    if (ctx.interactiveMode) {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
        (void)victorios::user::rawSyscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::ReadConsole), 0ULL, 0ULL, 2ULL);
    }

    ctx.keyboard.initialize();
    initOptionalFramebuffer(ctx);
    initOptionalPlatformDevices();
    if (ctx.interactiveMode || ctx.fbConsole.isActive()) {
        logDrvFbStep("[DRV] ps2 mouse\n");
        (void)ctx.mouse.initialize();
    }
    logDrvFbStep("[DRV] ipc loop ready\n");
    runDriverLoop(ctx);
}
