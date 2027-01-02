#include "DriverPlatformRuntime.hpp"

/// @brief Populate `IMC` corrected error counts and maximum `DIMM` temperature into `snap`.
/// @param rt Mutable platform runtime state.
/// @param snap Output `RAS` telemetry snapshot.
/// @satisfies VICTORIOS-SRV-DRV-001-18
static void collectImcRasTelemetry(PlatformRuntimeState& rt, victorios::ipc::PlatformRasSnapshot& snap) noexcept
{
    if (!rt.imcEdac.isReady() || (rt.imcBoundCount == 0U))
        return;
    uint64_t totalCe = 0ULL;
    uint32_t maxTemp = 0U;
    for (uint8_t i = 0U; i < rt.imcBoundCount; ++i) {
        ras::intel::xeon_imc_edac::ImcFaultReport rep {};
        if (rt.imcEdac.readChannelReport(rt.imcChannels[i], rep) != ras::intel::xeon_imc_edac::ImcEdacStatus::Ok)
            continue;
        totalCe += static_cast<uint64_t>(rep.evenCorrErrors) + static_cast<uint64_t>(rep.oddCorrErrors);
        if (rep.tempCelsius > maxTemp)
            maxTemp = rep.tempCelsius;
    }
    snap.imcCorrErrors = totalCe;
    snap.imcMaxTempC   = maxTemp;
    if (totalCe > rt.forwardedImcCe) {
        if (victorios::user::rawSyscall4(
                static_cast<uint64_t>(victorios::abi::SyscallNumber::EdacInfo), 0ULL, 1ULL, totalCe, 0ULL)
            == 0LL) {
            rt.forwardedImcCe = totalCe;
        }
    }
}

/// @brief Scan standard bus `00` Xeon `IIO` root ports and aggregate `AER` status into `snap`.
/// @param rt Mutable platform runtime state.
/// @param snap Output `RAS` telemetry snapshot.
/// @satisfies VICTORIOS-SRV-DRV-001-18
static void captureIioRasSummary(PlatformRuntimeState& rt, victorios::ipc::PlatformRasSnapshot& snap) noexcept
{
    if (!rt.iioRas.isReady())
        return;
    struct RootPortBdf {
        uint8_t dev;
        uint8_t fn;
    };
    static constexpr RootPortBdf kPorts[6] { { 1U, 0U }, { 1U, 1U }, { 2U, 0U }, { 2U, 2U }, { 3U, 0U }, { 3U, 2U } };
    bool captured = false;
    for (const RootPortBdf& port : kPorts) {
        ras::intel::xeon_iio_ras::IioFaultAttribution attr {};
        const victorios::hal::PciBdf rp { rt.info.ecamSegmentGroup, 0U, port.dev, port.fn };
        if (rt.iioRas.captureAttribution(rp, attr) != ras::intel::xeon_iio_ras::IioRasStatus::Ok)
            continue;
        if (!captured) {
            snap.iioGferrst  = attr.gferrst;
            snap.iioGnerrst  = attr.gnerrst;
            snap.iioSeverity = static_cast<uint8_t>(attr.severity);
            captured         = true;
        } else if (static_cast<uint8_t>(attr.severity) > snap.iioSeverity) {
            snap.iioSeverity = static_cast<uint8_t>(attr.severity);
        } else {
            // Keep highest observed severity.
        }
        snap.aerUncorr |= attr.aerUncorr;
        snap.aerCorr |= attr.aerCorr;
    }
}

/// @brief Handle `DriverOp::RasGetReport` filling a `128 B` `PlatformRasSnapshot`.
/// @param ctx Active driver server context.
/// @param rep Outgoing driver `IPC` reply message.
/// @satisfies VICTORIOS-SRV-DRV-001-18
static void handleRasGetReport(const DriverContext& ctx, victorios::ipc::IpcMessage& rep) noexcept
{
    pollAllPlatformIrqSlots();
    PlatformRuntimeState& rt = platformRuntime();
    victorios::ipc::PlatformRasSnapshot snap {};
    snap.ecamBus0          = static_cast<uint8_t>(rt.ecamBus0Mapped ? 1U : 0U);
    snap.ecamUncore        = static_cast<uint8_t>(rt.ecamUncoreMapped ? 1U : 0U);
    snap.iioRasBound       = static_cast<uint8_t>(rt.iioRas.isReady() ? 1U : 0U);
    snap.pcuRasBound       = static_cast<uint8_t>(rt.pcuRas.isReady() ? 1U : 0U);
    snap.imcChannels       = rt.imcBoundCount;
    snap.platformMsiMask   = rt.info.msiActiveMask;
    snap.irqSlotMask       = rt.info.irqSlotMask;
    snap.ehciCount         = rt.info.ehciCount;
    snap.usbHidEvents      = rt.usbHidEvents;
    snap.platformFailovers = rt.failoverGen;
    snap.platformIrqCount  = rt.platformIrqCount;
    uint32_t gpus          = 0U;
    for (size_t i = 0U; i < 4U; ++i) {
        if (rt.gk107glReady[i])
            ++gpus;
    }
    if (rt.ellesmereReady)
        ++gpus;
    snap.gpuCount = gpus;
    captureIioRasSummary(rt, snap);
    if (rt.pcuRas.isReady()) {
        ras::intel::xeon_pcu_ras::PcuFaultReport pcuRep {};
        if (rt.pcuRas.captureFaultReport(pcuRep) == ras::intel::xeon_pcu_ras::PcuRasStatus::Ok) {
            snap.pcuErrSrcLog = pcuRep.rawErrSrcLog;
            snap.pcuFlags     = static_cast<uint8_t>(pcuRep.resetCause.anyLatched ? 1U : 0U);
        }
    }
    collectImcRasTelemetry(rt, snap);
    __builtin_memcpy(ctx.sharedBuf->data, &snap, sizeof(snap));
    rep.regs[0] = 0ULL;
}

/// @brief Handle `DriverOp::AudioIo` querying `PlatformAudioInfo` or submitting `PCM` bytes.
/// @param ctx Active driver server context.
/// @param req Incoming driver `IPC` request message.
/// @param rep Outgoing driver `IPC` reply message.
/// @satisfies VICTORIOS-SRV-DRV-001-19
static void handleAudioIo(
    const DriverContext& ctx, const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep) noexcept
{
    PlatformRuntimeState& rt = platformRuntime();
    if (!rt.hdaPcm.isReady()) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoDev);
        return;
    }
    if (req.regs[0] == 0ULL) {
        if (!rt.hdaPcm.acknowledgeStreamIrq(rt.hdaMmioBase)) {
            // No new completion bit latched.
        }
        const victorios::ipc::PlatformAudioInfo info {
            .ready             = 1U,
            .codecAddr         = rt.hdaPcm.codecAddr(),
            .dacNid            = rt.hdaPcm.dacNid(),
            .pinNid            = rt.hdaPcm.pinNid(),
            .sampleRateHz      = audio::generic::hda::kHdaDefaultSampleRate,
            .channels          = 2U,
            .bitsPerSample     = 16U,
            .ringBytes         = audio::generic::hda::kHdaPcmRingBytes,
            .bytesSubmitted    = rt.hdaPcm.bytesSubmitted(),
            .streamCompletions = rt.hdaPcm.streamCompletions(),
        };
        __builtin_memcpy(ctx.sharedBuf->data, &info, sizeof(info));
        rep.regs[0] = 0ULL;
        return;
    }
    if (req.regs[0] == 1ULL) {
        const size_t clamped = (req.regs[1] > audio::generic::hda::kHdaPcmRingBytes)
            ? audio::generic::hda::kHdaPcmRingBytes
            : static_cast<size_t>(req.regs[1]);
        const size_t written = rt.hdaPcm.submitPcmBytes(ctx.sharedBuf->data, clamped);
        rt.hda.setOutputStreamRunning(true);
        rep.regs[0] = static_cast<uint64_t>(written);
        return;
    }
    rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Reserve a 4 kB-aligned `VRAM` slice strictly above the `16 MB` reserved region.
/// @param nextOff Current bump pointer updated on success.
/// @param reqBytes Requested buffer size in bytes (`0` defaults to `4096`).
/// @param limitBytes Exclusive upper bound of the device `VRAM` aperture.
/// @param outAlignedOff Receives the reserved `VRAM` offset on success.
/// @return True when space remained without overflow.
/// @satisfies VICTORIOS-SRV-DRV-001-20
static bool tryBumpVramOffset(
    uint64_t& nextOff, uint64_t reqBytes, uint64_t limitBytes, uint64_t& outAlignedOff) noexcept
{
    constexpr uint64_t kVramMinBase = 0x01000000ULL;
    const uint64_t base             = (nextOff < kVramMinBase) ? kVramMinBase : nextOff;
    if (base >= limitBytes)
        return false;
    const uint64_t raw = (reqBytes == 0ULL) ? 4096ULL : reqBytes;
    if (raw > (UINT64_MAX - 4095ULL))
        return false;
    const uint64_t aligned = (raw + 4095ULL) & ~4095ULL;
    if (aligned > (limitBytes - base))
        return false;
    outAlignedOff = base;
    nextOff       = base + aligned;
    return true;
}

/// @brief Submit a compute dispatch or display scanout update to a `GK107GL` `GPU`.
/// @param rt Mutable platform runtime state.
/// @param idx Validated `GK107GL` board index (`0..3`).
/// @param req Decoded `GPU` request payload.
/// @param outRep Populated `GPU` reply payload.
/// @satisfies VICTORIOS-SRV-DRV-001-20
static void executeGk107glComputeOrDisplay(PlatformRuntimeState& rt, size_t idx,
    const victorios::ipc::PlatformGpuRequest& req, victorios::ipc::PlatformGpuReply& outRep) noexcept
{
    gpu::nvidia::gk107gl::Gk107glDriver<victorios::hal::VolatileMmio, 200000U>& drv = rt.gk107gl[idx];
    if (req.op == static_cast<uint32_t>(victorios::ipc::PlatformGpuOp::SubmitDispatch)) {
        if (req.boundCount > 4U) {
            outRep.status = static_cast<int32_t>(victorios::abi::kErrInvalidArg);
            return;
        }
        gpu::nvidia::gk107gl::OpenClDispatchDesc desc {};
        desc.programGpuVa      = req.handleOrVa;
        desc.gridX             = req.gridX;
        desc.gridY             = (req.gridY > 0U) ? req.gridY : 1U;
        desc.gridZ             = (req.gridZ > 0U) ? req.gridZ : 1U;
        desc.groupX            = req.groupX;
        desc.groupY            = (req.groupY > 0U) ? req.groupY : 1U;
        desc.groupZ            = (req.groupZ > 0U) ? req.groupZ : 1U;
        desc.sharedMemoryBytes = req.sharedMemBytes;
        desc.boundCount        = static_cast<uint8_t>(req.boundCount);
        for (size_t b = 0U; b < 4U; ++b)
            desc.boundHandles[b] = req.boundHandles[b];
        uint64_t fence = 0ULL;
        if (drv.submitComputeDispatch(desc, fence) == gpu::nvidia::gk107gl::Gk107glStatus::Ok) {
            ++rt.gk107glDispatches[idx];
            outRep.value = fence;
        } else {
            outRep.status = static_cast<int32_t>(victorios::abi::kErrInvalidArg);
        }
        return;
    }
    if (req.op == static_cast<uint32_t>(victorios::ipc::PlatformGpuOp::SetDisplayScanout)) {
        const gpu::nvidia::gk107gl::DisplayModeConfig mode { req.gridX, req.groupX, req.groupY, req.sizeOrOffset,
            victorios::hal::PixelOrder::Bgrx32 };
        outRep.status = (drv.setDisplayMode(mode) == gpu::nvidia::gk107gl::Gk107glStatus::Ok)
            ? 0
            : static_cast<int32_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    outRep.status = static_cast<int32_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Execute one `PlatformGpuRequest` against a persistent `GK107GL` instance.
/// @param rt Mutable platform runtime state.
/// @param req Decoded `GPU` request payload.
/// @param outRep Populated `GPU` reply payload.
/// @satisfies VICTORIOS-SRV-DRV-001-20
static void executeGk107glCtl(PlatformRuntimeState& rt, const victorios::ipc::PlatformGpuRequest& req,
    victorios::ipc::PlatformGpuReply& outRep) noexcept
{
    const size_t idx = req.gpuIndex;
    if ((idx >= 4U) || !rt.gk107glReady[idx]) {
        outRep.status = static_cast<int32_t>(victorios::abi::kErrNoDev);
        return;
    }
    const victorios::ipc::Gk107glPlatformSlot& slot = rt.info.gk107gl[idx];
    outRep.ready                                    = 1U;
    outRep.bus                                      = slot.bus;
    outRep.device                                   = slot.device;
    outRep.function                                 = slot.function;
    outRep.vendorId                                 = gpu::nvidia::gk107gl::kNvidiaVendorId;
    outRep.deviceId                                 = slot.deviceId;
    using Op                                        = victorios::ipc::PlatformGpuOp;
    gpu::nvidia::gk107gl::Gk107glDriver<victorios::hal::VolatileMmio, 200000U>& drv = rt.gk107gl[idx];
    if (req.op == static_cast<uint32_t>(Op::QueryInfo)) {
        outRep.status = 0;
    } else if (req.op == static_cast<uint32_t>(Op::AllocBuffer)) {
        uint64_t h        = 0ULL;
        uint64_t allocOff = 0ULL;
        uint64_t candNext = rt.gk107glNextVramOff[idx];
        if (tryBumpVramOffset(candNext, req.sizeOrOffset, 0x08000000ULL, allocOff)
            && drv.openClBridge().registerBuffer(allocOff, h)) {
            rt.gk107glNextVramOff[idx] = candNext;
            ++rt.gk107glLiveBufs[idx];
            outRep.value = h;
        } else {
            outRep.status = static_cast<int32_t>(victorios::abi::kErrNoMem);
        }
    } else if (req.op == static_cast<uint32_t>(Op::FreeBuffer)) {
        if (drv.openClBridge().releaseBuffer(req.handleOrVa) && (rt.gk107glLiveBufs[idx] > 0U))
            --rt.gk107glLiveBufs[idx];
        else
            outRep.status = static_cast<int32_t>(victorios::abi::kErrInvalidArg);
    } else {
        executeGk107glComputeOrDisplay(rt, idx, req, outRep);
    }
    outRep.dispatches  = rt.gk107glDispatches[idx];
    outRep.liveBuffers = rt.gk107glLiveBufs[idx];
}

/// @brief Apply a primary mode update or tear-free page flip on Ellesmere.
/// @param rt Mutable platform runtime state.
/// @param req Decoded `GPU` request payload.
/// @param outRep Populated `GPU` reply payload.
/// @satisfies VICTORIOS-SRV-DRV-001-27
static void executeEllesmereDisplay(PlatformRuntimeState& rt, const victorios::ipc::PlatformGpuRequest& req,
    victorios::ipc::PlatformGpuReply& outRep) noexcept
{
    if ((req.gridX == 0U) && (req.groupX == 0U) && (req.groupY == 0U)) {
        outRep.status = (rt.ellesmere.flipDisplaySurface(rt.ellesmereActivePipe, req.sizeOrOffset)
                            == gpu::amd::ellesmere::EllesmereStatus::Ok)
            ? 0
            : static_cast<int32_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const gpu::amd::ellesmere::DisplayModeConfig mode { req.gridX, req.groupX, req.groupY, req.sizeOrOffset,
        victorios::hal::PixelOrder::Bgrx32, rt.ellesmereActivePipe };
    outRep.status = (rt.ellesmere.setDisplayMode(mode) == gpu::amd::ellesmere::EllesmereStatus::Ok)
        ? 0
        : static_cast<int32_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Submit a compute dispatch or display scanout update to `AMD` Ellesmere.
/// @param rt Mutable platform runtime state.
/// @param req Decoded `GPU` request payload.
/// @param outRep Populated `GPU` reply payload.
/// @satisfies VICTORIOS-SRV-DRV-001-20
static void executeEllesmereComputeOrDisplay(PlatformRuntimeState& rt, const victorios::ipc::PlatformGpuRequest& req,
    victorios::ipc::PlatformGpuReply& outRep) noexcept
{
    if (req.op == static_cast<uint32_t>(victorios::ipc::PlatformGpuOp::SubmitDispatch)) {
        if (req.boundCount > 4U) {
            outRep.status = static_cast<int32_t>(victorios::abi::kErrInvalidArg);
            return;
        }
        gpu::amd::ellesmere::OpenClDispatchDesc desc {};
        desc.shaderGpuVa = req.handleOrVa;
        desc.gridX       = req.gridX;
        desc.gridY       = (req.gridY > 0U) ? req.gridY : 1U;
        desc.gridZ       = (req.gridZ > 0U) ? req.gridZ : 1U;
        desc.groupX      = req.groupX;
        desc.groupY      = (req.groupY > 0U) ? req.groupY : 1U;
        desc.groupZ      = (req.groupZ > 0U) ? req.groupZ : 1U;
        desc.boundCount  = static_cast<uint8_t>(req.boundCount);
        for (size_t b = 0U; b < 4U; ++b)
            desc.boundHandles[b] = req.boundHandles[b];
        uint64_t fence = 0ULL;
        if (rt.ellesmere.submitComputeDispatch(desc, fence) == gpu::amd::ellesmere::EllesmereStatus::Ok) {
            ++rt.ellesmereDispatches;
            outRep.value = fence;
        } else {
            outRep.status = static_cast<int32_t>(victorios::abi::kErrInvalidArg);
        }
        return;
    }
    if (req.op == static_cast<uint32_t>(victorios::ipc::PlatformGpuOp::SetDisplayScanout)) {
        executeEllesmereDisplay(rt, req, outRep);
        return;
    }
    outRep.status = static_cast<int32_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Emit one diagnostic line reporting the discovered Ellesmere `DCE` 11.2 pipe and `HPD`.
/// @param pipe Active `DCE` 11.2 display pipe index `[0..5]`.
/// @param hpd True when `HPD` 1 sense reports a connected sink.
/// @satisfies VICTORIOS-SRV-DRV-001-27
static void logEllesmereDcePipe(uint8_t pipe, bool hpd) noexcept
{
    static const char kTmpl[] = "[VICTORIOS] Drv ellesmere dce: OK pipe=0 hpd=0\n";
    char buf[sizeof(kTmpl)] {};
    for (size_t i = 0U; i < sizeof(kTmpl); ++i)
        buf[i] = kTmpl[i];
    buf[39] = static_cast<char>('0' + static_cast<char>(pipe % 10U));
    buf[45] = hpd ? '1' : '0';
    logDrvBootMarker(buf, sizeof(kTmpl) - 1U);
}

/// @brief Bind the live Ellesmere `DCE` surface as fallback framebuffer console when headless.
/// @param ctx Active driver server context.
/// @param rt Persistent platform runtime state.
/// @param scanout Active pipe snapshot returned by `probeActiveDisplayPipe()`.
/// @satisfies VICTORIOS-SRV-DRV-001-27
static void tryBindEllesmereFallbackFb(
    DriverContext& ctx, PlatformRuntimeState& rt, const gpu::amd::ellesmere::Dce11ScanoutState& scanout) noexcept
{
    if (ctx.fbConsole.isActive() || !scanout.crtcEnabled || !scanout.grphEnabled || (rt.ellesmereVramVirt == nullptr)
        || (scanout.vramSurfaceOffset >= rt.ellesmereVramBytes)) {
        return;
    }
    const gpu::amd::ellesmere::DisplayModeConfig mode { scanout.width, scanout.height, scanout.pitchPixels,
        scanout.vramSurfaceOffset, victorios::hal::PixelOrder::Bgrx32, scanout.pipe };
    victorios::hal::FramebufferSurface surface {};
    if (!gpu::amd::ellesmere::exportFramebufferSurface(rt.ellesmereVramVirt, mode, rt.ellesmereVramBytes, surface))
        return;
    const victorios::boot::FramebufferInfo cand {
        .physicalBase      = rt.info.ellesmere.bar0VramPhys + scanout.vramSurfaceOffset,
        .sizeBytes         = rt.ellesmereVramBytes - scanout.vramSurfaceOffset,
        .width             = scanout.width,
        .height            = scanout.height,
        .pixelsPerScanLine = scanout.pitchPixels,
        .pixelFormat       = victorios::boot::FramebufferPixelFormat::Bgrx32,
    };
    if (!cand.isValid() || !ctx.fbConsole.initialize(surface))
        return;
    ctx.fbInfo = cand;
    ctx.terminal.initialize(&ctx.fbConsole);
    ctx.terminal.write("\x1b[1;33mVictoriOS (HMS Victory) Ellesmere DCE Framebuffer Ready\x1b[0m\n");
}

/// @brief Map Ellesmere `BAR0` `VRAM`, probe active `DCE` pipes, and bind fallback console.
/// @param ctx Active driver server context.
/// @satisfies VICTORIOS-SRV-DRV-001-27
void initEllesmereDisplaySurface(DriverContext& ctx) noexcept
{
    PlatformRuntimeState& rt = platformRuntime();
    if (!rt.ellesmereReady)
        return;
    constexpr uint64_t kDrvEllesmereVramVirt = 0x000070000E000000ULL;
    const int64_t vramBytesRaw               = victorios::user::sysQueryFrameSize(victorios::ipc::kDrvCapEllesmereVram);
    if ((vramBytesRaw > 0LL) && (rt.ellesmereVramVirt == nullptr)
        && (victorios::user::sysMapFrame(victorios::ipc::kDrvCapEllesmereVram, kDrvEllesmereVramVirt, true) == 0LL)) {
        rt.ellesmereVramVirt  = __builtin_bit_cast(uint8_t*, static_cast<uintptr_t>(kDrvEllesmereVramVirt));
        rt.ellesmereVramBytes = static_cast<uint64_t>(vramBytesRaw);
    }
    gpu::amd::ellesmere::Dce11ScanoutState scanout {};
    if (rt.ellesmere.probeActiveDisplayPipe(scanout) != gpu::amd::ellesmere::EllesmereStatus::Ok)
        return;
    rt.ellesmereActivePipe = scanout.pipe;
    logEllesmereDcePipe(scanout.pipe, scanout.hpdSense);
    tryBindEllesmereFallbackFb(ctx, rt, scanout);
}

/// @brief Execute one `PlatformGpuRequest` against the persistent `AMD` Ellesmere instance.
/// @param rt Mutable platform runtime state.
/// @param req Decoded `GPU` request payload.
/// @param outRep Populated `GPU` reply payload.
/// @satisfies VICTORIOS-SRV-DRV-001-20
static void executeEllesmereCtl(PlatformRuntimeState& rt, const victorios::ipc::PlatformGpuRequest& req,
    victorios::ipc::PlatformGpuReply& outRep) noexcept
{
    if (!rt.ellesmereReady) {
        outRep.status = static_cast<int32_t>(victorios::abi::kErrNoDev);
        return;
    }
    const victorios::ipc::EllesmerePlatformSlot& slot = rt.info.ellesmere;
    outRep.ready                                      = 1U;
    outRep.bus                                        = slot.bus;
    outRep.device                                     = slot.device;
    outRep.function                                   = slot.function;
    outRep.vendorId                                   = gpu::amd::ellesmere::kAmdVendorId;
    outRep.deviceId                                   = slot.deviceId;
    using Op                                          = victorios::ipc::PlatformGpuOp;
    if (req.op == static_cast<uint32_t>(Op::QueryInfo)) {
        outRep.status = 0;
    } else if (req.op == static_cast<uint32_t>(Op::AllocBuffer)) {
        uint64_t h        = 0ULL;
        uint64_t allocOff = 0ULL;
        uint64_t candNext = rt.ellesmereNextVramOff;
        if (tryBumpVramOffset(candNext, req.sizeOrOffset, 0x10000000ULL, allocOff)
            && rt.ellesmere.openClBridge().registerBuffer(allocOff, h)) {
            rt.ellesmereNextVramOff = candNext;
            ++rt.ellesmereLiveBufs;
            outRep.value = h;
        } else {
            outRep.status = static_cast<int32_t>(victorios::abi::kErrNoMem);
        }
    } else if (req.op == static_cast<uint32_t>(Op::FreeBuffer)) {
        if (rt.ellesmere.openClBridge().releaseBuffer(req.handleOrVa) && (rt.ellesmereLiveBufs > 0U))
            --rt.ellesmereLiveBufs;
        else
            outRep.status = static_cast<int32_t>(victorios::abi::kErrInvalidArg);
    } else {
        executeEllesmereComputeOrDisplay(rt, req, outRep);
    }
    outRep.dispatches  = rt.ellesmereDispatches;
    outRep.liveBuffers = rt.ellesmereLiveBufs;
}

/// @brief Handle `DriverOp::GpuCtl` dispatching `PlatformGpuRequest` to `GK107GL` or Ellesmere.
/// @param ctx Active driver server context.
/// @param rep Outgoing driver `IPC` reply message.
/// @satisfies VICTORIOS-SRV-DRV-001-20
static void handleGpuCtl(const DriverContext& ctx, victorios::ipc::IpcMessage& rep) noexcept
{
    victorios::ipc::PlatformGpuRequest req {};
    __builtin_memcpy(&req, ctx.sharedBuf->data, sizeof(req));
    victorios::ipc::PlatformGpuReply outRep {};
    PlatformRuntimeState& rt = platformRuntime();
    if (req.gpuIndex < 4U)
        executeGk107glCtl(rt, req, outRep);
    else if (req.gpuIndex == 4U)
        executeEllesmereCtl(rt, req, outRep);
    else
        outRep.status = static_cast<int32_t>(victorios::abi::kErrNoDev);
    __builtin_memcpy(ctx.sharedBuf->data, &outRep, sizeof(outRep));
    rep.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(outRep.status));
}

/// @brief Dispatch `DriverOp::{RasGetReport, AudioIo, GpuCtl}` against persistent runtime state.
/// @satisfies VICTORIOS-SRV-DRV-001-18
bool dispatchPlatformDriverOp(
    DriverContext& ctx, const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep) noexcept
{
    switch (static_cast<victorios::ipc::DriverOp>(req.label)) {
    case victorios::ipc::DriverOp::RasGetReport:
        handleRasGetReport(ctx, rep);
        return true;
    case victorios::ipc::DriverOp::AudioIo:
        handleAudioIo(ctx, req, rep);
        return true;
    case victorios::ipc::DriverOp::GpuCtl:
        handleGpuCtl(ctx, rep);
        return true;
    default:
        return false;
    }
}
