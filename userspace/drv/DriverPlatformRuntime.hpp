#pragma once

#include "DriverInternal.hpp"
#include "audio/generic/hda/HdaPcm.hpp"
#include "gpu/amd/ellesmere/EllesmereDriver.hpp"
#include "gpu/nvidia/gk107gl/Gk107glDriver.hpp"
#include "ras/intel/xeon_iio_ras/XeonIioRasDriver.hpp"
#include "ras/intel/xeon_imc_edac/XeonImcEdacDriver.hpp"
#include "ras/intel/xeon_pcu_ras/XeonPcuRasDriver.hpp"
#include "smbus/intel/i801/I801Driver.hpp"
#include "usb/generic/ehci/EhciDriver.hpp"
#include "usb/generic/xhci/XhciDriver.hpp"
#include "victorios/abi/Vdso.hpp"
#include "victorios/hal/UsbHidBoot.hpp"
#include "victorios/mm/Layout.hpp"

/// @brief Virtual address mapping the read-only `PlatformDeviceInfo` metadata page.
/// @satisfies VICTORIOS-SRV-DRV-001-22
inline constexpr uint64_t kDrvPlatInfoVirt = 0x0000700000500000ULL;

/// @brief Virtual address mapping `xHCI` `BAR0` `MMIO`.
/// @satisfies VICTORIOS-SRV-DRV-001-22
inline constexpr uint64_t kDrvXhciMmioVirt = 0x0000700000510000ULL;

/// @brief Virtual address mapping the `xHCI` `DMA` and scratchpad pool.
/// @satisfies VICTORIOS-SRV-DRV-001-22
inline constexpr uint64_t kDrvXhciDmaVirt = 0x0000700000520000ULL;

/// @brief Virtual address mapping primary `EHCI` `BAR0` `MMIO`.
/// @satisfies VICTORIOS-SRV-DRV-001-22
inline constexpr uint64_t kDrvEhci0MmioVirt = 0x0000700000580000ULL;

/// @brief Virtual address mapping primary `EHCI` `DMA` pool.
/// @satisfies VICTORIOS-SRV-DRV-001-22
inline constexpr uint64_t kDrvEhci0DmaVirt = 0x0000700000590000ULL;

/// @brief Virtual address mapping `HDA` `BAR0` `MMIO`.
/// @satisfies VICTORIOS-SRV-DRV-001-22
inline constexpr uint64_t kDrvHdaMmioVirt = 0x00007000005A0000ULL;

/// @brief Virtual address mapping the `16 kB` `HDA` `DMA` pool.
/// @satisfies VICTORIOS-SRV-DRV-001-16
inline constexpr uint64_t kDrvHdaDmaVirt = 0x00007000005B0000ULL;

/// @brief Virtual address mapping secondary `EHCI` `BAR0` `MMIO`.
/// @satisfies VICTORIOS-SRV-DRV-001-16
inline constexpr uint64_t kDrvEhci1MmioVirt = 0x00007000005C0000ULL;

/// @brief Virtual address mapping secondary `EHCI` `DMA` pool.
/// @satisfies VICTORIOS-SRV-DRV-001-16
inline constexpr uint64_t kDrvEhci1DmaVirt = 0x00007000005D0000ULL;

/// @brief Virtual address mapping the read-only bus `00` `ECAM` window (`1 MB`).
/// @satisfies VICTORIOS-SRV-DRV-001-16
inline constexpr uint64_t kDrvEcamBus0Virt = 0x0000700000600000ULL;

/// @brief Virtual address mapping the read-only uncore bus `0xFF` `ECAM` window (`1 MB`).
/// @satisfies VICTORIOS-SRV-DRV-001-16
inline constexpr uint64_t kDrvEcamUncoreVirt = 0x0000700000700000ULL;

/// @brief Persistent static `.bss` state holding all live Ring-3 platform drivers in `drv.elf`.
/// @satisfies VICTORIOS-SRV-DRV-001-16
struct PlatformRuntimeState {
    /// @brief Cached copy of the read-only kernel `PlatformDeviceInfo` metadata page.
    victorios::ipc::PlatformDeviceInfo info {};
    /// @brief True after this replica maps slot `17` (`PlatformDeviceInfo`).
    bool infoMapped { false };
    /// @brief True after this replica maps `MMIO` and `DMA` platform frames.
    bool framesMapped { false };
    /// @brief Persistent Intel `I801`/`ICH9` `SMBus` driver instance.
    smbus::intel::i801::I801Driver<Ring3I801PortIo> smbus {};
    /// @brief Persistent generic `xHCI` host controller driver instance.
    usb::generic::xhci::XhciDriver<victorios::hal::VolatileMmio, 200000U> xhci {};
    /// @brief True when `xHCI` completed initialisation and command ring verification.
    bool xhciReady { false };
    /// @brief Virtual base address of the mapped `xHCI` `DMA` pool (`DCBAA` at offset `0`).
    uint8_t* xhciDmaVirt { nullptr };
    /// @brief Virtual base address of the reserved `16 kB` `xHCI` `HID` context/ring slice.
    uint8_t* xhciHidVirt { nullptr };
    /// @brief Physical base address corresponding to `xhciHidVirt`.
    uint64_t xhciHidPhys { 0ULL };
    /// @brief Mapped virtual `BAR0` base address of `xHCI`.
    uintptr_t xhciMmioBase { 0U };
    /// @brief Doorbell array byte offset from `xhciMmioBase`.
    uint32_t xhciDbBase { 0U };
    /// @brief `xHCI` Device/Input Context slot stride in bytes (`32` or `64`).
    uint32_t xhciCtxSize { 32U };
    /// @brief Assigned `xHCI` device slot ID for the bound Boot keyboard (`0` when unbound).
    uint8_t xhciKbdSlot { 0U };
    /// @brief Device Context Index (`DCI`) for the keyboard Interrupt-`IN` endpoint.
    uint8_t xhciKbdDci { 0U };
    /// @brief Maximum packet size for the keyboard Interrupt-`IN` endpoint.
    uint16_t xhciKbdMps { 8U };
    /// @brief Producer write index on the `EP0` control transfer ring.
    uint8_t xhciEp0Idx { 0U };
    /// @brief Producer cycle bit on the `EP0` control transfer ring.
    uint8_t xhciEp0Cycle { 1U };
    /// @brief Producer write index on the keyboard Interrupt-`IN` transfer ring.
    uint8_t xhciIntrIdx { 0U };
    /// @brief Producer cycle bit on the keyboard Interrupt-`IN` transfer ring.
    uint8_t xhciIntrCycle { 1U };
    /// @brief True when an Interrupt-`IN` keyboard endpoint is configured and armed.
    bool xhciKbdArmed { false };
    /// @brief Persistent dual `EHCI` host controller driver instances.
    usb::generic::ehci::EhciDriver<victorios::hal::VolatileMmio, 20000000U> ehci[2] {};
    /// @brief Per-controller readiness flags for `ehci[0..1]`.
    bool ehciReady[2] {};
    /// @brief Discovered `USB` Boot-`HID` keyboard endpoint metadata per `EHCI` slot.
    victorios::hal::UsbBootHidEndpoint bootKbdEp[2] {};
    /// @brief Discovered `USB` Boot-`HID` mouse endpoint metadata per `EHCI` slot.
    victorios::hal::UsbBootHidEndpoint bootMouseEp[2] {};
    /// @brief Mapped `DMA` pool virtual address per `EHCI` slot.
    uint8_t* ehciDmaVirt[2] {};
    /// @brief Physical base address of `ehciDmaVirt` per `EHCI` slot.
    uint64_t ehciDmaPhys[2] {};
    /// @brief Periodic interrupt-`IN` report length per `EHCI` slot.
    uint16_t ehciIntrLen[2] {};
    /// @brief True when the armed `EHCI` interrupt endpoint is a Boot keyboard.
    bool ehciIntrIsKbd[2] {};
    /// @brief True when a periodic interrupt-`IN` `QH`/`qTD` is armed on the `EHCI` slot.
    bool ehciIntrArmed[2] {};
    /// @brief Stateful `USB` Boot keyboard report decoder.
    victorios::hal::UsbBootKeyboardTracker usbKbd {};
    /// @brief Stateful `USB` Boot mouse report decoder.
    victorios::hal::UsbBootMouseDecoder usbMouse {};
    /// @brief Persistent generic `HDA` controller driver instance.
    audio::generic::hda::HdaDriver<Ring3HdaMmio, 200000U> hda {};
    /// @brief Persistent stereo `16`-bit `48 kHz` `PCM` output engine over `hda`.
    audio::generic::hda::HdaPcmEngine<Ring3HdaMmio, 200000U> hdaPcm {};
    /// @brief Mapped virtual `BAR0` base address of `HDA`.
    uintptr_t hdaMmioBase { 0U };
    /// @brief Persistent `NVIDIA` `GK107GL` driver instances (`0..3`).
    gpu::nvidia::gk107gl::Gk107glDriver<victorios::hal::VolatileMmio, 200000U> gk107gl[4] {};
    /// @brief Per-`GPU` readiness flags for `gk107gl[0..3]`.
    bool gk107glReady[4] {};
    /// @brief Cumulative compute dispatches submitted per `GK107GL` `GPU`.
    uint64_t gk107glDispatches[4] {};
    /// @brief Count of live OpenCL buffer allocations per `GK107GL` `GPU`.
    uint32_t gk107glLiveBufs[4] {};
    /// @brief Next `VRAM` offset assigned to `GK107GL` buffer allocations.
    uint64_t gk107glNextVramOff[4] {};
    /// @brief Persistent `AMD` Ellesmere driver instance.
    gpu::amd::ellesmere::EllesmereDriver<victorios::hal::VolatileMmio, 200000U> ellesmere {};
    /// @brief True when Ellesmere `MEC` compute queue is bound and ready.
    bool ellesmereReady { false };
    /// @brief Cumulative compute dispatches submitted on Ellesmere.
    uint64_t ellesmereDispatches { 0ULL };
    /// @brief Count of live OpenCL buffer allocations on Ellesmere.
    uint32_t ellesmereLiveBufs { 0U };
    /// @brief Next `VRAM` offset assigned to Ellesmere buffer allocations.
    uint64_t ellesmereNextVramOff { 0ULL };
    /// @brief Mapped virtual base pointer of the Ellesmere `BAR0` `VRAM` display window.
    uint8_t* ellesmereVramVirt { nullptr };
    /// @brief Mapped byte size of `ellesmereVramVirt`.
    uint64_t ellesmereVramBytes { 0ULL };
    /// @brief Active `DCE` 11.2 display pipe discovered on Ellesmere (`0..5`).
    uint8_t ellesmereActivePipe { 0U };
    /// @brief Persistent Xeon E5 v4 `IIO` `RAS` driver instance.
    ras::intel::xeon_iio_ras::XeonIioRasDriver<victorios::hal::VolatileMmio> iioRas {};
    /// @brief Persistent Xeon E5 v4 `IMC` `EDAC` driver instance.
    ras::intel::xeon_imc_edac::XeonImcEdacDriver<victorios::hal::VolatileMmio> imcEdac {};
    /// @brief Bound `IMC` error-reporting channel coordinates (`0..3`).
    ras::intel::xeon_imc_edac::ImcChannelInfo imcChannels[4] {};
    /// @brief Number of populated entries in `imcChannels`.
    uint8_t imcBoundCount { 0U };
    /// @brief Cumulative hardware `CE` count already forwarded to the kernel.
    uint64_t forwardedImcCe { 0ULL };
    /// @brief Persistent Xeon E5 v4 `PCU` `RAS` driver instance.
    ras::intel::xeon_pcu_ras::XeonPcuRasDriver<victorios::hal::VolatileMmio> pcuRas {};
    /// @brief True when bus `00` `ECAM` window is mapped read-only.
    bool ecamBus0Mapped { false };
    /// @brief True when uncore bus `0xFF` `ECAM` window is mapped read-only.
    bool ecamUncoreMapped { false };
    /// @brief Cumulative `USB` Boot-`HID` events decoded by `drv.elf`.
    uint64_t usbHidEvents { 0ULL };
    /// @brief Cumulative platform Active-Standby failover re-initialisations.
    uint64_t failoverGen { 0ULL };
    /// @brief Cumulative platform hardware `IRQ` signals acknowledged.
    uint64_t platformIrqCount { 0ULL };
    /// @brief Last monotonic tick during which active `USB` `IRQ` slots were polled.
    uint64_t lastIrqPollTick { UINT64_MAX };
};

/// @brief Read monotonic timer ticks via `vDSO` with syscall fallback.
/// @return Non-negative monotonic tick count, or zero when unavailable.
/// @satisfies VICTORIOS-SRV-DRV-001-16
inline uint64_t readDriverTicksFast() noexcept
{
    victorios::abi::VdsoSnapshot snap {};
    const volatile victorios::abi::VdsoClockData* const vdso = __builtin_bit_cast(
        const volatile victorios::abi::VdsoClockData*, static_cast<uintptr_t>(victorios::mm::kUserVdsoPageAddr));
    if (victorios::abi::readVdsoSnapshot(vdso, snap))
        return snap.timerTicks;
    const int64_t ticks = victorios::user::sysGetTicks();
    return ticks > 0LL ? static_cast<uint64_t>(ticks) : 0ULL;
}

/// @brief Return singleton static `.bss` platform runtime state owned by `drv.elf`.
/// @return Mutable reference to `PlatformRuntimeState`.
/// @satisfies VICTORIOS-SRV-DRV-001-16
PlatformRuntimeState& platformRuntime() noexcept;

/// @brief Map read-only `ECAM` windows and bind Xeon `IIO`/`IMC`/`PCU` `RAS` drivers.
/// @satisfies VICTORIOS-SRV-DRV-001-23
void initPlatformRasDrivers() noexcept;

/// @brief Poll all populated platform `Irq` capability slots (`33..41`).
/// @satisfies VICTORIOS-SRV-DRV-001-17
void pollAllPlatformIrqSlots() noexcept;

/// @brief Poll active `USB` `HID` rings and tick-gated `USB` `IRQ` slots.
/// @param ctx Active driver server context.
/// @satisfies VICTORIOS-SRV-DRV-001-17
void pollPlatformIrqsAndUsbHid(DriverContext& ctx) noexcept;

/// @brief Re-initialise persistent platform drivers inside a promoted Standby `drv.elf`.
/// @satisfies VICTORIOS-SRV-DRV-001-17
void reinitPlatformDevicesAfterPromote() noexcept;

/// @brief Map Ellesmere `BAR0` `VRAM`, probe active `DCE` pipes, and bind fallback console.
/// @param ctx Active driver server context.
/// @satisfies VICTORIOS-SRV-DRV-001-27
void initEllesmereDisplaySurface(DriverContext& ctx) noexcept;

/// @brief Write a boot progress step to the active framebuffer terminal only.
/// @param text Null-terminated ASCII diagnostic line.
/// @satisfies VICTORIOS-SRV-DRV-001-28
void logDrvFbStep(const char* text) noexcept;

/// @brief Emit a boot marker to `COM1` serial and mirror it to the framebuffer terminal.
/// @param text Character buffer holding the marker text.
/// @param len Byte length of `text`.
/// @satisfies VICTORIOS-SRV-DRV-001-28
void logDrvBootMarker(const char* text, size_t len) noexcept;

/// @brief Log the first `VFS` ramdisk fetch request and return the ramdisk byte size.
/// @param ctx Active driver server context.
/// @return Ramdisk byte size (`ctx.ramdiskBytes`).
/// @satisfies VICTORIOS-SRV-DRV-001-28
uint64_t noteDrvRamdiskFetch(const DriverContext& ctx) noexcept;

/// @brief Enumerate connected `xHCI` root ports and bind the first Boot-`HID` keyboard.
/// @param mmioBase Mapped virtual base address of `xHCI` `BAR0`.
/// @param dmaVirt Mapped virtual base address of the `xHCI` `DMA` pool.
/// @param dmaPhys Physical base address of `dmaVirt`.
/// @param dmaBytes Total byte length of the mapped `xHCI` `DMA` pool.
/// @satisfies VICTORIOS-SRV-DRV-001-30
void initXhciBootKeyboard(uintptr_t mmioBase, uint8_t* dmaVirt, uint64_t dmaPhys, uint32_t dmaBytes) noexcept;

/// @brief Poll completed `xHCI` events, decode Boot keyboard reports, and re-arm transfers.
/// @param ctx Active driver server context.
/// @satisfies VICTORIOS-SRV-DRV-001-30
void pollXhciBootKeyboard(DriverContext& ctx) noexcept;

/// @brief Return and clear a pending `USB` Mac `Cmd` tap or Copilot `F23` diagnostics event.
/// @return True once per detected `USB` diagnostics trigger.
/// @satisfies VICTORIOS-SRV-DRV-001-30
bool consumeUsbDiagEvent() noexcept;

/// @brief Dispatch `DriverOp::{RasGetReport, AudioIo, GpuCtl}` against persistent runtime state.
/// @param ctx Active driver server context.
/// @param req Incoming driver `IPC` request message.
/// @param rep Outgoing driver `IPC` reply message.
/// @return True when `req.label` was handled by this unit.
/// @satisfies VICTORIOS-SRV-DRV-001-18
bool dispatchPlatformDriverOp(
    DriverContext& ctx, const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep) noexcept;
