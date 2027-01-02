#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::ipc {

/// @brief Capability slot inside `drv.elf` holding `I801` `SMBus` `I/O` port range.
/// @satisfies VICTORIOS-SRV-DRV-001-14
inline constexpr uint32_t kDrvCapI801Io = 9U;

/// @brief Capability slot inside `drv.elf` holding `xHCI` `BAR0` `MMIO`.
/// @satisfies VICTORIOS-SRV-DRV-001-14
inline constexpr uint32_t kDrvCapXhciMmio = 10U;

/// @brief Capability slot inside `drv.elf` holding `xHCI` `DMA` and scratchpad pool.
/// @satisfies VICTORIOS-SRV-DRV-001-14
inline constexpr uint32_t kDrvCapXhciDma = 11U;

/// @brief Capability slot inside `drv.elf` holding primary `EHCI` `BAR0` `MMIO`.
/// @satisfies VICTORIOS-SRV-DRV-001-14
inline constexpr uint32_t kDrvCapEhci0Mmio = 12U;

/// @brief Capability slot inside `drv.elf` holding primary `EHCI` `DMA` pool.
/// @satisfies VICTORIOS-SRV-DRV-001-14
inline constexpr uint32_t kDrvCapEhci0Dma = 13U;

/// @brief Capability slot inside `drv.elf` holding `HDA` `BAR0` `MMIO`.
/// @satisfies VICTORIOS-SRV-DRV-001-14
inline constexpr uint32_t kDrvCapHdaMmio = 14U;

/// @brief Capability slot inside `drv.elf` holding `HDA` `DMA` pool (`16 kB`).
/// @satisfies VICTORIOS-SRV-DRV-001-14
inline constexpr uint32_t kDrvCapHdaDma = 15U;

/// @brief Capability slot inside `drv.elf` holding read-only `PlatformDeviceInfo`.
/// @satisfies VICTORIOS-SRV-DRV-001-14
inline constexpr uint32_t kDrvCapPlatformInfo = 17U;

/// @brief First capability slot (`18..25`) holding `GK107GL` `MMIO`/`DMA` pairs.
/// @satisfies VICTORIOS-SRV-DRV-001-14
inline constexpr uint32_t kDrvCapGk107glBase = 18U;

/// @brief First capability slot (`26..28`) holding Ellesmere `BAR5`, `BAR2`, `DMA`.
/// @satisfies VICTORIOS-SRV-DRV-001-14
inline constexpr uint32_t kDrvCapEllesmereBase = 26U;

/// @brief Capability slot holding read-only bus `00` `ECAM` window (`1 MB`).
/// @satisfies VICTORIOS-SRV-DRV-001-21
inline constexpr uint32_t kDrvCapEcamBus0 = 29U;

/// @brief Capability slot holding read-only uncore bus `0xFF` `ECAM` window (`1 MB`).
/// @satisfies VICTORIOS-SRV-DRV-001-21
inline constexpr uint32_t kDrvCapEcamUncore = 30U;

/// @brief Capability slot holding secondary `EHCI` `BAR0` `MMIO`.
/// @satisfies VICTORIOS-SRV-DRV-001-21
inline constexpr uint32_t kDrvCapEhci1Mmio = 31U;

/// @brief Capability slot holding secondary `EHCI` `DMA` pool.
/// @satisfies VICTORIOS-SRV-DRV-001-21
inline constexpr uint32_t kDrvCapEhci1Dma = 32U;

/// @brief Capability slot holding `xHCI` `Irq` capability.
/// @satisfies VICTORIOS-SRV-DRV-001-21
inline constexpr uint32_t kDrvCapXhciIrq = 33U;

/// @brief Capability slot holding primary `EHCI` `Irq` capability.
/// @satisfies VICTORIOS-SRV-DRV-001-21
inline constexpr uint32_t kDrvCapEhci0Irq = 34U;

/// @brief Capability slot holding secondary `EHCI` `Irq` capability.
/// @satisfies VICTORIOS-SRV-DRV-001-21
inline constexpr uint32_t kDrvCapEhci1Irq = 35U;

/// @brief Capability slot holding `HDA` `Irq` capability.
/// @satisfies VICTORIOS-SRV-DRV-001-21
inline constexpr uint32_t kDrvCapHdaIrq = 36U;

/// @brief Capability slot holding Ellesmere `Irq` capability.
/// @satisfies VICTORIOS-SRV-DRV-001-21
inline constexpr uint32_t kDrvCapEllesmereIrq = 37U;

/// @brief First capability slot (`38..41`) holding `GK107GL` `Irq` capabilities.
/// @satisfies VICTORIOS-SRV-DRV-001-21
inline constexpr uint32_t kDrvCapGk107glIrqBase = 38U;

/// @brief Capability slot holding the `AMD` Ellesmere `BAR0` `VRAM` display window (`16 MB`).
/// @satisfies VICTORIOS-SRV-DRV-001-26
inline constexpr uint32_t kDrvCapEllesmereVram = 42U;

/// @brief Read-only metadata record describing one discovered `NVIDIA` `GK107GL` `GPU`.
/// @satisfies VICTORIOS-SRV-DRV-001-10
struct Gk107glPlatformSlot {
    /// @brief `PCI` bus number.
    uint8_t bus { 0U };
    /// @brief `PCI` device slot `[0..31]`.
    uint8_t device { 0U };
    /// @brief `PCI` function index `[0..7]`.
    uint8_t function { 0U };
    /// @brief Legacy `IRQ` line from configuration space.
    uint8_t irqLine { 0U };
    /// @brief `PCI` device identifier (`0x0FF2`, `0x0FFA`, or `0x0FFE`).
    uint16_t deviceId { 0U };
    /// @brief `PCI` subsystem device identifier.
    uint16_t subsysDeviceId { 0U };
    /// @brief Decoded 64-bit physical `BAR1` `VRAM` base address.
    uint64_t bar1VramPhys { 0ULL };
    /// @brief Decoded 64-bit physical `BAR3` instance base address.
    uint64_t bar3InstPhys { 0ULL };
};

static_assert(sizeof(Gk107glPlatformSlot) == 24U, "Gk107glPlatformSlot must be 24 bytes");

/// @brief Read-only metadata record describing one discovered `AMD` Ellesmere `GPU`.
/// @satisfies VICTORIOS-SRV-DRV-001-10
struct EllesmerePlatformSlot {
    /// @brief `PCI` bus number.
    uint8_t bus { 0U };
    /// @brief `PCI` device slot `[0..31]`.
    uint8_t device { 0U };
    /// @brief `PCI` function index `[0..7]`.
    uint8_t function { 0U };
    /// @brief Legacy `IRQ` line from configuration space.
    uint8_t irqLine { 0U };
    /// @brief `PCI` device identifier (`0x67DF`, `0x67EF`, or `0x6FDF`).
    uint16_t deviceId { 0U };
    /// @brief `PCI` subsystem device identifier.
    uint16_t subsysDeviceId { 0U };
    /// @brief Decoded 64-bit physical `BAR0` `VRAM` base address.
    uint64_t bar0VramPhys { 0ULL };
    /// @brief Decoded 64-bit physical `BAR2` doorbell base address.
    uint64_t bar2DoorbellPhys { 0ULL };
};

static_assert(sizeof(EllesmerePlatformSlot) == 24U, "EllesmerePlatformSlot must be 24 bytes");

/// @brief Read-only metadata page passing discovered platform device parameters to `drv.elf`.
/// @satisfies VICTORIOS-SRV-DRV-001-10
struct PlatformDeviceInfo {
    /// @brief Decoded 32-byte-aligned `SMBus` `I/O` port base address from `BAR4`.
    uint16_t i801IoBase { 0U };
    /// @brief Non-zero when hardware `SPD_WD` protects `DIMM` `SPD` writes.
    uint8_t i801SpdWriteDisabled { 0U };
    /// @brief Bitmask (`0`:`i801`, `1`:`xHCI`, `2`:`EHCI0`, `3`:`HDA`, `4`:`GK107GL`, `5`:`Ellesmere`, `6`:`EHCI1`).
    uint8_t presentMask { 0U };
    /// @brief Page-relative byte offset of primary `EHCI` `BAR0`.
    uint32_t ehciBarOffset { 0U };
    /// @brief Byte size allocated for the `xHCI` `DMA` and scratchpad pool.
    uint32_t xhciDmaBytes { 0U };
    /// @brief Number of populated entries in `gk107gl` (`0..4`).
    uint8_t gk107glCount { 0U };
    /// @brief Number of attached `EHCI` controllers (`0..2`).
    uint8_t ehciCount { 0U };
    /// @brief Page-relative byte offset of secondary `EHCI` `BAR0`.
    uint16_t ehci1BarOffset { 0U };
    /// @brief Discovered `NVIDIA` `GK107GL` `GPU` aperture records.
    Gk107glPlatformSlot gk107gl[4] {};
    /// @brief Discovered `AMD` Ellesmere `GPU` aperture record.
    EllesmerePlatformSlot ellesmere {};
    /// @brief Parsed `ACPI` `MCFG` segment group number.
    uint16_t ecamSegmentGroup { 0U };
    /// @brief Non-zero when slot `29` holds a read-only bus `00` `ECAM` frame.
    uint8_t ecamBus0Present { 0U };
    /// @brief Non-zero when slot `30` holds a read-only bus `0xFF` `ECAM` frame.
    uint8_t ecamUncorePresent { 0U };
    /// @brief Non-zero when `00:05.2` `IIO` `RAS` was discovered.
    uint8_t iioRasPresent { 0U };
    /// @brief Non-zero when `ff:1e.0`/`1e.2` `PCU` `RAS` was discovered.
    uint8_t pcuPresent { 0U };
    /// @brief Count of discovered `IMC` error-reporting functions (`0..4`).
    uint8_t imcChannelCount { 0U };
    /// @brief Reserved alignment byte.
    uint8_t rasPad { 0U };
    /// @brief Discovered `IMC` `PCI` device numbers on bus `0xFF`.
    uint8_t imcDevices[4] {};
    /// @brief Discovered `IMC` `PCI` function numbers on bus `0xFF`.
    uint8_t imcFunctions[4] {};
    /// @brief Bitmask of platform devices configured for `MSI` or routed `Irq` capabilities.
    uint32_t msiActiveMask { 0U };
    /// @brief Bitmask indicating populated `Irq` capability slots (`0`:`xHCI`..`8`:`GK107GL[3]`).
    uint32_t irqSlotMask { 0U };
};

static_assert(sizeof(PlatformDeviceInfo) == 160U, "PlatformDeviceInfo must be 160 bytes");

/// @brief Fixed-size `RAS` telemetry snapshot exported by `drv.elf` to `/proc/ras`.
/// @satisfies VICTORIOS-SRV-DRV-001-15
struct PlatformRasSnapshot {
    /// @brief Non-zero when bus `00` `ECAM` window is mapped.
    uint8_t ecamBus0 { 0U };
    /// @brief Non-zero when uncore bus `0xFF` `ECAM` window is mapped.
    uint8_t ecamUncore { 0U };
    /// @brief Non-zero when `IIO` `RAS` (`00:05.2`) is bound.
    uint8_t iioRasBound { 0U };
    /// @brief Non-zero when `PCU` `RAS` (`ff:1e.*`) is bound.
    uint8_t pcuRasBound { 0U };
    /// @brief Bound `IMC` error-reporting channel count (`0..4`).
    uint8_t imcChannels { 0U };
    /// @brief `IIO` fault severity classification.
    uint8_t iioSeverity { 0U };
    /// @brief `PCU` latched reset-cause flags.
    uint8_t pcuFlags { 0U };
    /// @brief Reserved alignment byte.
    uint8_t reserved { 0U };
    /// @brief Latched `IIO` `GFERRST` value.
    uint32_t iioGferrst { 0U };
    /// @brief Latched `IIO` `GNERRST` value.
    uint32_t iioGnerrst { 0U };
    /// @brief Latched root-port `AER` uncorrectable status.
    uint32_t aerUncorr { 0U };
    /// @brief Latched root-port `AER` correctable status.
    uint32_t aerCorr { 0U };
    /// @brief Raw `PCU` `MCA_ERR_SRC_LOG` register value.
    uint32_t pcuErrSrcLog { 0U };
    /// @brief Bitmask of active platform `MSI` routes.
    uint32_t platformMsiMask { 0U };
    /// @brief Aggregate corrected `ECC` error count across bound `IMC` channels.
    uint64_t imcCorrErrors { 0ULL };
    /// @brief Maximum observed `DIMM` temperature in degrees Celsius.
    uint32_t imcMaxTempC { 0U };
    /// @brief Active `EHCI` controller count (`0..2`).
    uint32_t ehciCount { 0U };
    /// @brief Count of `USB` Boot-`HID` input events decoded by `drv.elf`.
    uint64_t usbHidEvents { 0ULL };
    /// @brief Count of completed platform Active-Standby failover re-initialisations.
    uint64_t platformFailovers { 0ULL };
    /// @brief Aggregate hardware `IRQ` signals acknowledged across platform slots.
    uint64_t platformIrqCount { 0ULL };
    /// @brief Bitmask of populated platform `Irq` capability slots.
    uint32_t irqSlotMask { 0U };
    /// @brief Count of attached `GK107GL` and Ellesmere `GPU` instances.
    uint32_t gpuCount { 0U };
    /// @brief Reserved tail padding for stable wire layout.
    uint8_t pad[48] {};
};

static_assert(sizeof(PlatformRasSnapshot) == 128U, "PlatformRasSnapshot must be 128 bytes");

/// @brief Fixed-size `HDA` `PCM` audio stream status payload for `/dev/audio0`.
/// @satisfies VICTORIOS-SRV-DRV-001-15
struct PlatformAudioInfo {
    /// @brief Non-zero when the `HDA` `PCM` engine is initialised.
    uint8_t ready { 0U };
    /// @brief Active output codec address (`0..14`).
    uint8_t codecAddr { 0U };
    /// @brief Active output `DAC` node identifier.
    uint8_t dacNid { 0U };
    /// @brief Active output pin node identifier.
    uint8_t pinNid { 0U };
    /// @brief Configured sample rate in `Hz` (`48000`).
    uint32_t sampleRateHz { 0U };
    /// @brief Active channel count (`2`).
    uint16_t channels { 0U };
    /// @brief Sample width in bits (`16`).
    uint16_t bitsPerSample { 0U };
    /// @brief Active `BDL` ring capacity in bytes.
    uint32_t ringBytes { 0U };
    /// @brief Cumulative `PCM` bytes submitted through `/dev/audio0`.
    uint64_t bytesSubmitted { 0ULL };
    /// @brief Cumulative stream completion acknowledgements.
    uint64_t streamCompletions { 0ULL };
};

static_assert(sizeof(PlatformAudioInfo) == 32U, "PlatformAudioInfo must be 32 bytes");

/// @brief Operations accepted by `DriverOp::GpuCtl` and `VfsOp::GpuCtl`.
/// @satisfies VICTORIOS-SRV-DRV-001-15
enum class PlatformGpuOp : uint32_t {
    /// @brief Query topology, bridge status, and bound queue metadata.
    QueryInfo = 1U,
    /// @brief Allocate a generation-tagged `VRAM` buffer handle.
    AllocBuffer = 2U,
    /// @brief Release a previously allocated buffer handle.
    FreeBuffer = 3U,
    /// @brief Validate and submit one compute dispatch to the hardware ring.
    SubmitDispatch = 4U,
    /// @brief Configure or query native primary display scanout.
    SetDisplayScanout = 5U
};

/// @brief Fixed-size request wire payload for `/dev/gpu*` and `/dev/ellesmere0`.
/// @satisfies VICTORIOS-SRV-DRV-001-15
struct PlatformGpuRequest {
    /// @brief Requested `PlatformGpuOp` opcode.
    uint32_t op { 0U };
    /// @brief Zero-based target `GPU` index (`0..3` `GK107GL`, `4` Ellesmere).
    uint32_t gpuIndex { 0U };
    /// @brief Buffer handle or shader `GPU` virtual address.
    uint64_t handleOrVa { 0ULL };
    /// @brief Buffer byte size or scanout `VRAM` offset.
    uint64_t sizeOrOffset { 0ULL };
    /// @brief Global work-group X dimension or scanout width.
    uint32_t gridX { 0U };
    /// @brief Local work-group X dimension or scanout height.
    uint32_t groupX { 0U };
    /// @brief Local work-group Y dimension or scanout pitch.
    uint32_t groupY { 0U };
    /// @brief Local work-group Z dimension or shared memory bytes.
    uint32_t groupZ { 0U };
    /// @brief Global work-group Y dimension (`0` defaults to `1`).
    uint32_t gridY { 0U };
    /// @brief Global work-group Z dimension (`0` defaults to `1`).
    uint32_t gridZ { 0U };
    /// @brief Count of valid buffer handles in `boundHandles` (`0..4`).
    uint32_t boundCount { 0U };
    /// @brief Dynamic shared memory bytes per work-group.
    uint32_t sharedMemBytes { 0U };
    /// @brief Generation-tagged buffer handles bound to a compute dispatch.
    uint64_t boundHandles[4] {};
    /// @brief Reserved extension arguments.
    uint8_t reserved[40] {};
};

static_assert(sizeof(PlatformGpuRequest) == 128U, "PlatformGpuRequest must be 128 bytes");

/// @brief Fixed-size reply wire payload for `/dev/gpu*` and `/dev/ellesmere0`.
/// @satisfies VICTORIOS-SRV-DRV-001-15
struct PlatformGpuReply {
    /// @brief Zero on success, or negative errno.
    int32_t status { 0 };
    /// @brief Non-zero when hardware ring is bound and ready.
    uint8_t ready { 0U };
    /// @brief `PCI` bus number.
    uint8_t bus { 0U };
    /// @brief `PCI` device number.
    uint8_t device { 0U };
    /// @brief `PCI` function number.
    uint8_t function { 0U };
    /// @brief Allocated buffer handle or fence sequence value.
    uint64_t value { 0ULL };
    /// @brief Cumulative dispatches submitted on this `GPU`.
    uint64_t dispatches { 0ULL };
    /// @brief Cumulative `VRAM` buffer allocations active on this `GPU`.
    uint32_t liveBuffers { 0U };
    /// @brief Vendor identifier (`0x10DE` or `0x1002`).
    uint16_t vendorId { 0U };
    /// @brief Device identifier.
    uint16_t deviceId { 0U };
    /// @brief Reserved tail padding for stable wire layout.
    uint8_t pad[32] {};
};

static_assert(sizeof(PlatformGpuReply) == 64U, "PlatformGpuReply must be 64 bytes");

} // namespace victorios::ipc
