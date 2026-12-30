#include "DriverPlatformRuntime.hpp"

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
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort boot marker log
        (void)victorios::user::sysWriteDebug(kRasOk, sizeof(kRasOk) - 1U);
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

/// @brief Poll platform `Irq` capabilities (`33..41`) and bounded `xHCI` events.
/// @satisfies VICTORIOS-SRV-DRV-001-17
void pollPlatformIrqsAndUsbHid(DriverContext& ctx) noexcept
{
    if (!ctx.interactiveMode && !ctx.fbConsole.isActive())
        return;
    PlatformRuntimeState& rt = platformRuntime();
    if (!rt.infoMapped)
        return;
    for (uint32_t i = 0U; i < 9U; ++i)
        pollSinglePlatformIrqSlot(rt, i);
    if (!rt.xhciReady)
        return;
    for (uint32_t n = 0U; n < 4U; ++n) {
        usb::generic::xhci::XhciTrb evt {};
        if (rt.xhci.pollEvent(evt) != usb::generic::xhci::XhciStatus::Ok)
            break;
    }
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
