#include "DriverPlatformRuntime.hpp"

/// @brief Write a boot progress step to the active framebuffer terminal only.
/// @param text Null-terminated ASCII diagnostic line.
/// @satisfies VICTORIOS-SRV-DRV-001-28
void logDrvFbStep(const char* text) noexcept
{
    if (text == nullptr)
        return;
    size_t len = 0U;
    while ((len < 128U) && (text[len] != '\0'))
        ++len;
    if (len == 0U)
        return;
    DriverContext& ctx = drvContext();
    if (ctx.fbConsole.isActive() && !ctx.graphicsModeActive && !ctx.overlayActive)
        ctx.terminal.write(victorios::types::StringView(text, len));
}

/// @brief Emit a boot marker to `COM1` serial and mirror it to the framebuffer terminal.
/// @param text Character buffer holding the marker text.
/// @param len Byte length of `text`.
/// @satisfies VICTORIOS-SRV-DRV-001-28
void logDrvBootMarker(const char* text, size_t len) noexcept
{
    if ((text == nullptr) || (len == 0U))
        return;
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort boot diagnostic marker
    (void)victorios::user::sysWriteDebug(text, len);
    DriverContext& ctx = drvContext();
    if (ctx.fbConsole.isActive() && !ctx.graphicsModeActive && !ctx.overlayActive)
        ctx.terminal.write(victorios::types::StringView(text, len));
}

/// @brief Log the first `VFS` ramdisk fetch request and return the ramdisk byte size.
/// @param ctx Active driver server context.
/// @return Ramdisk byte size (`ctx.ramdiskBytes`).
/// @satisfies VICTORIOS-SRV-DRV-001-28
uint64_t noteDrvRamdiskFetch(const DriverContext& ctx) noexcept
{
    static bool logged = false;
    if (!logged) {
        logged = true;
        logDrvFbStep("[DRV] vfs ramdisk fetch\n");
    }
    return ctx.ramdiskBytes;
}

/// @brief Return singleton static `.bss` platform runtime state owned by `drv.elf`.
/// @satisfies VICTORIOS-SRV-DRV-001-17
PlatformRuntimeState& platformRuntime() noexcept
{
    static PlatformRuntimeState state {};
    return state;
}

/// @brief Bind Xeon `IIO` `RAS` (`00:05.2`) when present in the mapped bus `00` `ECAM` window.
/// @param rt Mutable platform runtime state.
/// @satisfies VICTORIOS-SRV-DRV-001-23
static void bindIioRasDriver(PlatformRuntimeState& rt) noexcept
{
    if (!rt.ecamBus0Mapped || (rt.info.iioRasPresent == 0U))
        return;
    const victorios::hal::McfgSegment seg { 0ULL, rt.info.ecamSegmentGroup, 0U, 0xFEU };
    const uintptr_t base = static_cast<uintptr_t>(kDrvEcamBus0Virt);
    const victorios::hal::PciBdf bdf { rt.info.ecamSegmentGroup, 0U, 0x05U, 0x02U };
    uint32_t ids = 0U;
    if (!victorios::hal::PcieEcamSpace<victorios::hal::VolatileMmio>::readConfig32(seg, base, bdf, 0U, ids))
        return;
    ras::intel::xeon_iio_ras::XeonIioRasDeviceInfo devInfo {};
    devInfo.bus      = 0U;
    devInfo.device   = 0x05U;
    devInfo.function = 0x02U;
    devInfo.vendorId = static_cast<uint16_t>(ids & 0xFFFFU);
    devInfo.deviceId = static_cast<uint16_t>(ids >> 16U);
    if (rt.iioRas.initialize(seg, base, devInfo) != ras::intel::xeon_iio_ras::IioRasStatus::Ok) {
        // Keep iioRas unbound on non-Xeon platforms.
    }
}

/// @brief Bind Xeon `PCU` and `IMC` `EDAC` drivers when uncore bus `0xFF` `ECAM` is mapped.
/// @param rt Mutable platform runtime state.
/// @satisfies VICTORIOS-SRV-DRV-001-23
static void bindUncoreRasDrivers(PlatformRuntimeState& rt) noexcept
{
    if (!rt.ecamUncoreMapped)
        return;
    const victorios::hal::McfgSegment uncoreSeg { 0ULL, rt.info.ecamSegmentGroup, 0xFFU, 0xFFU };
    const uintptr_t base = static_cast<uintptr_t>(kDrvEcamUncoreVirt);
    if (rt.info.pcuPresent != 0U) {
        if (rt.pcuRas.initialize(uncoreSeg, base) != ras::intel::xeon_pcu_ras::PcuRasStatus::Ok) {
            // Keep pcuRas unbound if segment validation fails.
        }
    }
    if (rt.info.imcChannelCount == 0U)
        return;
    if (rt.imcEdac.initialize(uncoreSeg, base) != ras::intel::xeon_imc_edac::ImcEdacStatus::Ok)
        return;
    const uint8_t count = static_cast<uint8_t>((rt.info.imcChannelCount <= 4U) ? rt.info.imcChannelCount : 4U);
    rt.imcBoundCount    = 0U;
    for (uint8_t i = 0U; i < count; ++i) {
        const uint8_t dev = rt.info.imcDevices[i];
        const uint8_t fn  = rt.info.imcFunctions[i];
        const victorios::hal::PciBdf bdf { rt.info.ecamSegmentGroup, 0xFFU, dev, fn };
        uint32_t ids = 0U;
        if (!victorios::hal::PcieEcamSpace<victorios::hal::VolatileMmio>::readConfig32(uncoreSeg, base, bdf, 0U, ids))
            continue;
        rt.imcChannels[rt.imcBoundCount++] = ras::intel::xeon_imc_edac::ImcChannelInfo {
            .mc       = static_cast<uint8_t>((dev == 0x17U) ? 1U : 0U),
            .channel  = static_cast<uint8_t>((fn >= 2U) ? (fn - 2U) : 0U),
            .bus      = 0xFFU,
            .device   = dev,
            .function = fn,
            .deviceId = static_cast<uint16_t>(ids >> 16U),
        };
    }
}

/// @brief Map read-only `ECAM` windows and bind Xeon `IIO`/`IMC`/`PCU` `RAS` drivers.
/// @satisfies VICTORIOS-SRV-DRV-001-23
void initPlatformRasDrivers() noexcept
{
    PlatformRuntimeState& rt = platformRuntime();
    if (!rt.ecamBus0Mapped && (rt.info.ecamBus0Present != 0U)
        && (victorios::user::sysMapFrame(victorios::ipc::kDrvCapEcamBus0, kDrvEcamBus0Virt, false) == 0LL)) {
        rt.ecamBus0Mapped = true;
    }
    if (!rt.ecamUncoreMapped && (rt.info.ecamUncorePresent != 0U)
        && (victorios::user::sysMapFrame(victorios::ipc::kDrvCapEcamUncore, kDrvEcamUncoreVirt, false) == 0LL)) {
        rt.ecamUncoreMapped = true;
    }
    bindIioRasDriver(rt);
    bindUncoreRasDrivers(rt);
    if (rt.ecamBus0Mapped) {
        static const char kRasOk[] = "[VICTORIOS] Drv ras: OK\n";
        logDrvBootMarker(kRasOk, sizeof(kRasOk) - 1U);
    }
}

/// @brief Poll and acknowledge one populated platform `Irq` capability slot.
/// @param rt Mutable platform runtime state.
/// @param idx Zero-based platform `Irq` index (`0..8`).
/// @satisfies VICTORIOS-SRV-DRV-001-17
static void pollSinglePlatformIrqSlot(PlatformRuntimeState& rt, uint32_t idx) noexcept
{
    if ((rt.info.irqSlotMask & (1U << idx)) == 0U)
        return;
    const uint32_t slot = victorios::ipc::kDrvCapXhciIrq + idx;
    const int64_t rc    = victorios::user::sysIrqWait(slot, 0ULL, 1ULL);
    if (rc <= 0LL)
        return;
    rt.platformIrqCount += static_cast<uint64_t>(rc);
    if (((idx == 1U) || (idx == 2U)) && rt.ehciReady[idx - 1U]) {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - acknowledge latched EHCI status bits
        (void)rt.ehci[idx - 1U].acknowledgeInterrupt();
    }
    if ((idx == 3U) && rt.hdaPcm.isReady()) {
        if (!rt.hdaPcm.acknowledgeStreamIrq(rt.hdaMmioBase)) {
            // Non-stream global HDA interrupt cause.
        }
        if (rt.hda.acknowledgeInterrupt() == 0U) {
            // No pending INTSTS bits left latched.
        }
    }
    if (victorios::user::sysIrqAck(slot) != 0LL) {
        // Continue polling remaining platform IRQ slots.
    }
}

/// @brief Re-arm a completed periodic `EHCI` interrupt-`IN` `qTD` with the next data toggle.
/// @param rt Mutable platform runtime state.
/// @param slot Zero-based `EHCI` slot index (`0` or `1`).
/// @param nextDt Next `USB` data toggle bit (`0` or `1`).
/// @satisfies VICTORIOS-SRV-DRV-001-25
static void rearmEhciPeriodicQtd(PlatformRuntimeState& rt, size_t slot, uint32_t nextDt) noexcept
{
    uint8_t* const dmaVirt = rt.ehciDmaVirt[slot];
    const uint64_t dmaPhys = rt.ehciDmaPhys[slot];
    const uint16_t repLen  = rt.ehciIntrLen[slot];
    uint32_t bufs[5] {};
    uint32_t exts[5] {};
    if (!usb::generic::ehci::populateEhciQtdBuffers(dmaPhys + 0x2300ULL, repLen, true, bufs, exts)) {
        rt.ehciIntrArmed[slot] = false;
        return;
    }
    for (size_t i = 0U; i < 8U; ++i)
        dmaVirt[0x2300U + i] = 0U;
    auto* qh  = static_cast<volatile usb::generic::ehci::EhciQh*>(static_cast<void*>(dmaVirt + 0x2200U));
    auto* qtd = static_cast<volatile usb::generic::ehci::EhciQtd*>(static_cast<void*>(dmaVirt + 0x2280U));
    for (size_t i = 0U; i < usb::generic::ehci::kEhciMaxQtdPages; ++i) {
        qtd->buffer[i]    = bufs[i];
        qtd->extBuffer[i] = exts[i];
    }
    qtd->nextQtd    = 1U;
    qtd->altNextQtd = 1U;
    qh->token       = 0U;
    qtd->token      = (nextDt << 31U) | (static_cast<uint32_t>(repLen) << 16U) | (1U << 15U) | (3U << 10U) | (1U << 8U)
        | usb::generic::ehci::kQtdTokenActive;
    asm volatile("" ::: "memory");
    qh->nextQtd = static_cast<uint32_t>((dmaPhys + 0x2280ULL) & 0xFFFFFFFFULL);
}

/// @brief Decode one completed Boot-`HID` report payload into `ctx.inputQueue`.
/// @param ctx Active driver server context.
/// @param rt Mutable platform runtime state.
/// @param slot Zero-based `EHCI` slot index (`0` or `1`).
/// @param got Completed report byte length.
/// @satisfies VICTORIOS-SRV-DRV-001-25
static void dispatchEhciHidReport(DriverContext& ctx, PlatformRuntimeState& rt, size_t slot, size_t got) noexcept
{
    const uint64_t ticks        = readDriverTicksFast();
    const uint8_t* const repBuf = rt.ehciDmaVirt[slot] + 0x2300U;
    if (rt.ehciIntrIsKbd[slot] && (got >= 8U)) {
        char ascii[7] {};
        rt.usbHidEvents += rt.usbKbd.decodeReport(repBuf, got, ticks, ctx.inputQueue, ascii);
        for (size_t k = 0U; (k < sizeof(ascii)) && (ascii[k] != '\0'); ++k)
            processInputByte(ctx, ascii[k]);
    } else if (!rt.ehciIntrIsKbd[slot] && (got >= 3U)) {
        rt.usbHidEvents += rt.usbMouse.decodeReport(repBuf, got, ticks, ctx.inputQueue);
    } else {
        // Ignore short interrupt-IN reports cleanly.
    }
}

/// @brief Decode one completed periodic `EHCI` Boot-`HID` report and re-arm its `qTD`.
/// @param ctx Active driver server context.
/// @param rt Mutable platform runtime state.
/// @param slot Zero-based `EHCI` slot index (`0` or `1`).
/// @satisfies VICTORIOS-SRV-DRV-001-25
static void pollEhciPeriodicHidSlot(DriverContext& ctx, PlatformRuntimeState& rt, size_t slot) noexcept
{
    if (!rt.ehciReady[slot] || !rt.ehciIntrArmed[slot] || (rt.ehciDmaVirt[slot] == nullptr))
        return;
    uint8_t* const dmaVirt = rt.ehciDmaVirt[slot];
    auto* qh               = static_cast<volatile usb::generic::ehci::EhciQh*>(static_cast<void*>(dmaVirt + 0x2200U));
    auto* qtd              = static_cast<volatile usb::generic::ehci::EhciQtd*>(static_cast<void*>(dmaVirt + 0x2280U));
    const uint32_t tok     = qtd->token;
    if ((tok & usb::generic::ehci::kQtdTokenActive) != 0U)
        return;
    if ((tok & usb::generic::ehci::kQtdTokenHalted) != 0U) {
        qh->nextQtd            = 1U;
        rt.ehciIntrArmed[slot] = false;
        pollSinglePlatformIrqSlot(rt, static_cast<uint32_t>(1U + slot));
        return;
    }
    const uint32_t rem = (tok >> 16U) & 0x7FFFU;
    const size_t got   = (rem <= rt.ehciIntrLen[slot]) ? static_cast<size_t>(rt.ehciIntrLen[slot] - rem) : 0U;
    dispatchEhciHidReport(ctx, rt, slot, got);
    rearmEhciPeriodicQtd(rt, slot, (tok >> 31U) & 1U);
    pollSinglePlatformIrqSlot(rt, static_cast<uint32_t>(1U + slot));
}

/// @brief Poll all populated platform `Irq` capability slots (`33..41`).
/// @satisfies VICTORIOS-SRV-DRV-001-17
void pollAllPlatformIrqSlots() noexcept
{
    PlatformRuntimeState& rt = platformRuntime();
    if (!rt.infoMapped)
        return;
    for (uint32_t i = 0U; i < 9U; ++i)
        pollSinglePlatformIrqSlot(rt, i);
}

/// @brief Poll active `USB` `HID` rings and tick-gated `USB` `IRQ` slots.
/// @satisfies VICTORIOS-SRV-DRV-001-17
void pollPlatformIrqsAndUsbHid(DriverContext& ctx) noexcept
{
    PlatformRuntimeState& rt = platformRuntime();
    if (!rt.infoMapped)
        return;
    pollEhciPeriodicHidSlot(ctx, rt, 0U);
    pollEhciPeriodicHidSlot(ctx, rt, 1U);
    const uint64_t nowTick = readDriverTicksFast();
    if (nowTick != rt.lastIrqPollTick) {
        rt.lastIrqPollTick = nowTick;
        if (rt.xhciReady)
            pollSinglePlatformIrqSlot(rt, 0U);
        if (rt.ehciReady[0])
            pollSinglePlatformIrqSlot(rt, 1U);
        if (rt.ehciReady[1])
            pollSinglePlatformIrqSlot(rt, 2U);
    }
    pollXhciBootKeyboard(ctx);
}

/// @brief Re-initialise persistent platform drivers inside a promoted Standby `drv.elf`.
/// @satisfies VICTORIOS-SRV-DRV-001-17
void reinitPlatformDevicesAfterPromote() noexcept
{
    PlatformRuntimeState& rt = platformRuntime();
    rt.usbKbd.reset();
    rt.usbMouse.reset();
    initOptionalPlatformDevices();
    ++rt.failoverGen;
    if (rt.infoMapped) {
        static const char kFailoverOk[] = "[VICTORIOS] Drv platform failover: OK\n";
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort failover log
        (void)victorios::user::sysWriteDebug(kFailoverOk, sizeof(kFailoverOk) - 1U);
    }
}
