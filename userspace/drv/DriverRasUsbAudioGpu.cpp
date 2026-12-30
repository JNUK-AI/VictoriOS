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
        const uint64_t delta = totalCe - rt.forwardedImcCe;
        if (victorios::user::rawSyscall4(
                static_cast<uint64_t>(victorios::abi::SyscallNumber::EdacInfo), 0ULL, 1ULL, delta, 0ULL)
            == 0LL) {
            rt.forwardedImcCe = totalCe;
        }
    }
}

/// @brief Handle `DriverOp::RasGetReport` filling a `128 B` `PlatformRasSnapshot`.
/// @param ctx Active driver server context.
/// @param rep Outgoing driver `IPC` reply message.
/// @satisfies VICTORIOS-SRV-DRV-001-18
static void handleRasGetReport(const DriverContext& ctx, victorios::ipc::IpcMessage& rep) noexcept
{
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
    uint32_t gpus          = rt.info.gk107glCount <= 4U ? rt.info.gk107glCount : 4U;
    if (rt.ellesmereReady)
        ++gpus;
    snap.gpuCount = gpus;
    if (rt.iioRas.isReady()) {
        ras::intel::xeon_iio_ras::IioFaultAttribution attr {};
        const victorios::hal::PciBdf rp { rt.info.ecamSegmentGroup, 0U, 3U, 0U };
        if (rt.iioRas.captureAttribution(rp, attr) == ras::intel::xeon_iio_ras::IioRasStatus::Ok) {
            snap.iioSeverity = static_cast<uint8_t>(attr.severity);
            snap.iioGferrst  = attr.gferrst;
            snap.iioGnerrst  = attr.gnerrst;
            snap.aerUncorr   = attr.aerUncorr;
            snap.aerCorr     = attr.aerCorr;
        }
    }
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
        gpu::nvidia::gk107gl::OpenClDispatchDesc desc {};
        desc.programGpuVa = req.handleOrVa;
        desc.gridX        = req.gridX;
        desc.groupX       = req.groupX;
        desc.groupY       = (req.groupY > 0U) ? req.groupY : 1U;
        desc.groupZ       = (req.groupZ > 0U) ? req.groupZ : 1U;
        uint64_t fence    = 0ULL;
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
        uint64_t h = 0ULL;
        if (drv.openClBridge().registerBuffer(rt.gk107glNextVramOff[idx], h)) {
            rt.gk107glNextVramOff[idx] += (req.sizeOrOffset > 0ULL) ? req.sizeOrOffset : 4096ULL;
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

/// @brief Submit a compute dispatch or display scanout update to `AMD` Ellesmere.
/// @param rt Mutable platform runtime state.
/// @param req Decoded `GPU` request payload.
/// @param outRep Populated `GPU` reply payload.
/// @satisfies VICTORIOS-SRV-DRV-001-20
static void executeEllesmereComputeOrDisplay(PlatformRuntimeState& rt, const victorios::ipc::PlatformGpuRequest& req,
    victorios::ipc::PlatformGpuReply& outRep) noexcept
{
    if (req.op == static_cast<uint32_t>(victorios::ipc::PlatformGpuOp::SubmitDispatch)) {
        gpu::amd::ellesmere::OpenClDispatchDesc desc {};
        desc.shaderGpuVa = req.handleOrVa;
        desc.gridX       = req.gridX;
        desc.groupX      = req.groupX;
        desc.groupY      = (req.groupY > 0U) ? req.groupY : 1U;
        desc.groupZ      = (req.groupZ > 0U) ? req.groupZ : 1U;
        uint64_t fence   = 0ULL;
        if (rt.ellesmere.submitComputeDispatch(desc, fence) == gpu::amd::ellesmere::EllesmereStatus::Ok) {
            ++rt.ellesmereDispatches;
            outRep.value = fence;
        } else {
            outRep.status = static_cast<int32_t>(victorios::abi::kErrInvalidArg);
        }
        return;
    }
    if (req.op == static_cast<uint32_t>(victorios::ipc::PlatformGpuOp::SetDisplayScanout)) {
        const gpu::amd::ellesmere::DisplayModeConfig mode { req.gridX, req.groupX, req.groupY, req.sizeOrOffset,
            victorios::hal::PixelOrder::Bgrx32 };
        outRep.status = (rt.ellesmere.setDisplayMode(mode) == gpu::amd::ellesmere::EllesmereStatus::Ok)
            ? 0
            : static_cast<int32_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    outRep.status = static_cast<int32_t>(victorios::abi::kErrInvalidArg);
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
        uint64_t h = 0ULL;
        if (rt.ellesmere.openClBridge().registerBuffer(rt.ellesmereNextVramOff, h)) {
            rt.ellesmereNextVramOff += (req.sizeOrOffset > 0ULL) ? req.sizeOrOffset : 4096ULL;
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
