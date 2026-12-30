#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding `NVIDIA` Kepler `GK107GL` `GRID` `K1` `GPU` driver interfaces.
namespace gpu::nvidia::gk107gl {

/// @brief `NVIDIA` `PCI` vendor identifier.
/// @satisfies VICTORIOS-DRV-GK107GL-001-01
inline constexpr uint16_t kNvidiaVendorId = 0x10DEU;

/// @brief `NVIDIA` `GK107GL` `GRID` `K1` device identifier (`05:00.0` through `08:00.0`).
/// @satisfies VICTORIOS-DRV-GK107GL-001-01
inline constexpr uint16_t kGridK1DeviceId = 0x0FF2U;

/// @brief `NVIDIA` `GRID` `K1` subsystem vendor identifier.
/// @satisfies VICTORIOS-DRV-GK107GL-001-01
inline constexpr uint16_t kGridK1SubsysVendorId = 0x10DEU;

/// @brief `NVIDIA` `GRID` `K1` subsystem device identifier.
/// @satisfies VICTORIOS-DRV-GK107GL-001-01
inline constexpr uint16_t kGridK1SubsysDeviceId = 0x1012U;

/// @brief `NVIDIA` `GK107GL` Quadro K600 sibling device identifier.
/// @satisfies VICTORIOS-DRV-GK107GL-001-01
inline constexpr uint16_t kQuadroK600DeviceId = 0x0FFAU;

/// @brief `NVIDIA` `GK107GL` Quadro K2000 sibling device identifier.
/// @satisfies VICTORIOS-DRV-GK107GL-001-01
inline constexpr uint16_t kQuadroK2000DeviceId = 0x0FFEU;

/// @brief `BAR0` `MMIO` register aperture size on host (`16 MB`).
/// @satisfies VICTORIOS-DRV-GK107GL-001-01
inline constexpr uint32_t kBar0MmioBytes = 0x01000000U;

/// @brief `BAR1` `VRAM` aperture size on host (`128 MB`).
/// @satisfies VICTORIOS-DRV-GK107GL-001-01
inline constexpr uint64_t kBar1VramBytes = 0x08000000ULL;

/// @brief `BAR3` instance and mapping aperture size on host (`32 MB`).
/// @satisfies VICTORIOS-DRV-GK107GL-001-01
inline constexpr uint64_t kBar3InstBytes = 0x02000000ULL;

/// @brief `PCI` configuration offset for Vendor and Device identifiers.
/// @satisfies VICTORIOS-DRV-GK107GL-001-02
inline constexpr uint8_t kPciRegVendorDevice = 0x00U;

/// @brief `PCI` configuration offset for Command and Status words.
/// @satisfies VICTORIOS-DRV-GK107GL-001-02
inline constexpr uint8_t kPciRegCommandStatus = 0x04U;

/// @brief `PCI` configuration offset for Revision and Class Code.
/// @satisfies VICTORIOS-DRV-GK107GL-001-02
inline constexpr uint8_t kPciRegClassRev = 0x08U;

/// @brief `PCI` configuration offset for 32-bit `BAR0` `MMIO` base.
/// @satisfies VICTORIOS-DRV-GK107GL-001-02
inline constexpr uint8_t kPciRegBar0 = 0x10U;

/// @brief `PCI` configuration offset for 64-bit `BAR1` low dword.
/// @satisfies VICTORIOS-DRV-GK107GL-001-02
inline constexpr uint8_t kPciRegBar1Low = 0x14U;

/// @brief `PCI` configuration offset for 64-bit `BAR3` low dword.
/// @satisfies VICTORIOS-DRV-GK107GL-001-02
inline constexpr uint8_t kPciRegBar3Low = 0x1CU;

/// @brief `PCI` configuration offset for Subsystem Vendor and Device identifiers.
/// @satisfies VICTORIOS-DRV-GK107GL-001-02
inline constexpr uint8_t kPciRegSubsys = 0x2CU;

/// @brief `PCI` configuration offset for Interrupt Line and Pin.
/// @satisfies VICTORIOS-DRV-GK107GL-001-02
inline constexpr uint8_t kPciRegInterrupt = 0x3CU;

/// @brief `PCI` command mask enabling `MMIO` decoding and bus-master `DMA`.
/// @satisfies VICTORIOS-DRV-GK107GL-001-02
inline constexpr uint32_t kPciCmdMemAndBusMaster = 0x00000006U;

/// @brief Maximum `GK107GL` `GPU` functions fitted on one `GRID` `K1` board.
/// @satisfies VICTORIOS-DRV-GK107GL-001-03
inline constexpr size_t kMaxGridK1Gpus = 4U;

/// @brief `NV_PMC_BOOT_0` register offset (`BAR0`).
/// @satisfies VICTORIOS-DRV-GK107GL-002-01
inline constexpr uint32_t kRegPmcBoot0 = 0x000000U;

/// @brief Chipset mask extracting architecture and implementation bits from `NV_PMC_BOOT_0`.
/// @satisfies VICTORIOS-DRV-GK107GL-002-01
inline constexpr uint32_t kGk107ChipIdMask = 0x1FF00000U;

/// @brief Expected `NV_PMC_BOOT_0` chip identifier value for `GK107` (`NVE7`).
/// @satisfies VICTORIOS-DRV-GK107GL-002-01
inline constexpr uint32_t kGk107ChipIdValue = 0x0E700000U;

/// @brief `NV_PMC_INTR_0` register offset (`BAR0`).
/// @satisfies VICTORIOS-DRV-GK107GL-002-01
inline constexpr uint32_t kRegPmcIntr0 = 0x000100U;

/// @brief `NV_PMC_INTR_EN_0` register offset (`BAR0`).
/// @satisfies VICTORIOS-DRV-GK107GL-002-01
inline constexpr uint32_t kRegPmcIntrEn0 = 0x000140U;

/// @brief `NV_PMC_ENABLE` engine power and reset register offset (`BAR0`).
/// @satisfies VICTORIOS-DRV-GK107GL-002-01
inline constexpr uint32_t kRegPmcEnable = 0x000200U;

/// @brief `NV_PMC_ENABLE` bitmask covering `PFIFO`, `PGRAPH`, and copy engine (`CE`).
/// @satisfies VICTORIOS-DRV-GK107GL-002-01
inline constexpr uint32_t kPmcEnableEnginesMask = 0x00201100U;

/// @brief `NV_PBUS_BAR0_WINDOW` register offset selecting `PRAMIN` `VRAM` base (`BAR0`).
/// @satisfies VICTORIOS-DRV-GK107GL-002-01
inline constexpr uint32_t kRegPbusBar0Window = 0x001700U;

/// @brief `NV_PFIFO_INTR_0` register offset (`BAR0`).
/// @satisfies VICTORIOS-DRV-GK107GL-002-05
inline constexpr uint32_t kRegPfifoIntr0 = 0x002100U;

/// @brief `NV_PFIFO_INTR_EN_0` register offset (`BAR0`).
/// @satisfies VICTORIOS-DRV-GK107GL-002-05
inline constexpr uint32_t kRegPfifoIntrEn0 = 0x002140U;

/// @brief `NV_PFIFO_RUNLIST_BASE` register offset (`BAR0`).
/// @satisfies VICTORIOS-DRV-GK107GL-002-05
inline constexpr uint32_t kRegPfifoRunlistBase = 0x002270U;

/// @brief `NV_PFIFO_RUNLIST` trigger register offset (`BAR0`).
/// @satisfies VICTORIOS-DRV-GK107GL-002-05
inline constexpr uint32_t kRegPfifoRunlist = 0x002274U;

/// @brief `NV_PFIFO_ENG_RUNLIST_BASE` register offset (`BAR0`).
/// @satisfies VICTORIOS-DRV-GK107GL-002-05
inline constexpr uint32_t kRegPfifoEngRunlistBase = 0x002630U;

/// @brief Pending bit in `NV_PFIFO_ENG_RUNLIST_BASE` indicating active runlist update.
/// @satisfies VICTORIOS-DRV-GK107GL-002-05
inline constexpr uint32_t kPfifoEngRunlistPendingBit = 1U << 20U;

/// @brief `PFIFO` channel control region base offset (`BAR0`).
/// @satisfies VICTORIOS-DRV-GK107GL-002-05
inline constexpr uint32_t kRegPfifoChanCtrlBase = 0x800000U;

/// @brief `USERD` `GP_GET` read-pointer register offset.
/// @satisfies VICTORIOS-DRV-GK107GL-002-05
inline constexpr uint32_t kRegUserdGpGetOffset = 0x000088U;

/// @brief `USERD` `GP_PUT` write-pointer doorbell register offset.
/// @satisfies VICTORIOS-DRV-GK107GL-002-05
inline constexpr uint32_t kRegUserdGpPutOffset = 0x00008CU;

/// @brief `NV_PTIMER_TIME_0` low timestamp register offset (`BAR0`).
/// @satisfies VICTORIOS-DRV-GK107GL-002-06
inline constexpr uint32_t kRegPtimerTime0 = 0x009400U;

/// @brief `NV_PTIMER_TIME_1` high timestamp register offset (`BAR0`).
/// @satisfies VICTORIOS-DRV-GK107GL-002-06
inline constexpr uint32_t kRegPtimerTime1 = 0x009410U;

/// @brief `NV_PTHERM_TEMP` die temperature register offset (`BAR0`, bits `[8:0]` in `°C`).
/// @satisfies VICTORIOS-DRV-GK107GL-002-06
inline constexpr uint32_t kRegPthermTemp = 0x020400U;

/// @brief `NV_PFB_CSTATUS` framebuffer size status register offset (`BAR0`).
/// @satisfies VICTORIOS-DRV-GK107GL-002-06
inline constexpr uint32_t kRegPfbCstatus = 0x10020CU;

/// @brief `NV_PFB_PRI_MMU_CTRL` TLB control register offset (`BAR0`).
/// @satisfies VICTORIOS-DRV-GK107GL-002-06
inline constexpr uint32_t kRegMmuTlbCtrl = 0x100C80U;

/// @brief `NV_PFB_PRI_MMU_INVALIDATE_PDB` page-directory register offset (`BAR0`).
/// @satisfies VICTORIOS-DRV-GK107GL-002-06
inline constexpr uint32_t kRegMmuInvalidatePdb = 0x100CB8U;

/// @brief `NV_PFB_PRI_MMU_INVALIDATE` TLB flush trigger register offset (`BAR0`).
/// @satisfies VICTORIOS-DRV-GK107GL-002-06
inline constexpr uint32_t kRegMmuInvalidate = 0x100CBCU;

/// @brief Default bounded poll iteration limit.
/// @satisfies VICTORIOS-DRV-GK107GL-002-06
inline constexpr uint32_t kDefaultPollLimit = 64U;

/// @brief Typed outcome codes returned by `Gk107glDriver` operations.
/// @satisfies VICTORIOS-DRV-GK107GL-001-03
enum class Gk107glStatus : uint8_t {
    /// @brief Operation completed without error.
    Ok = 0U,
    /// @brief Caller supplied an invalid argument, offset, or handle.
    InvalidArgument = 1U,
    /// @brief Controller has not completed setup.
    NotReady = 2U,
    /// @brief Firmware `ROM` failed signature, checksum, or bounds checks.
    InvalidVbios = 3U,
    /// @brief `VRAM` or ring space is exhausted.
    OutOfMemory = 4U,
    /// @brief Bounded polling limit expired waiting for hardware.
    Timeout = 5U,
    /// @brief Hardware boot identifier did not match `GK107`.
    HardwareMismatch = 6U,
};

/// @brief Fixed-size metadata record for a discovered `NVIDIA` `GK107GL` `GPU`.
/// @satisfies VICTORIOS-DRV-GK107GL-001-03
struct Gk107glDeviceInfo {
    /// @brief `PCI` bus number.
    uint8_t bus { 0U };
    /// @brief `PCI` device slot `[0..31]`.
    uint8_t device { 0U };
    /// @brief `PCI` function index `[0..7]`.
    uint8_t function { 0U };
    /// @brief Legacy `IRQ` line from configuration space.
    uint8_t irqLine { 0U };
    /// @brief `PCI` vendor identifier.
    uint16_t vendorId { 0U };
    /// @brief `PCI` device identifier.
    uint16_t deviceId { 0U };
    /// @brief `PCI` subsystem vendor identifier.
    uint16_t subsysVendorId { 0U };
    /// @brief `PCI` subsystem device identifier.
    uint16_t subsysDeviceId { 0U };
    /// @brief Decoded 32-bit physical `BAR0` `MMIO` base address.
    uint64_t bar0MmioPhys { 0ULL };
    /// @brief Decoded 64-bit physical `BAR1` `VRAM` base address.
    uint64_t bar1VramPhys { 0ULL };
    /// @brief Decoded 64-bit physical `BAR3` instance base address.
    uint64_t bar3InstPhys { 0ULL };
};

/// @brief Check whether a `PCI` vendor and device pair matches supported `GK107GL` hardware.
/// @param vendorId 16-bit `PCI` vendor identifier.
/// @param deviceId 16-bit `PCI` device identifier.
/// @return True for `GRID` `K1`, Quadro K600, and Quadro K2000.
/// @satisfies VICTORIOS-DRV-GK107GL-001-04
bool isSupportedGk107glId(uint16_t vendorId, uint16_t deviceId) noexcept;

/// @brief Check whether a `PCI` class word matches `VGA`, 3D controller, or display controller.
/// @param classRev Raw 32-bit `PCI` class and revision dword.
/// @return True when class matches a `GPU` display or compute controller.
/// @satisfies VICTORIOS-DRV-GK107GL-001-04
bool isNvidiaGpuPciClass(uint32_t classRev) noexcept;

/// @brief Decode a 32-bit or 64-bit `MMIO` `BAR` pair with power-of-two alignment.
/// @param barLow Raw low `BAR` dword.
/// @param barHigh Raw high `BAR` dword (`0` for 32-bit `BAR0`).
/// @param minAlign Required power-of-two byte alignment.
/// @return Valid physical base address, or zero when invalid or I/O-space.
/// @satisfies VICTORIOS-DRV-GK107GL-001-04
uint64_t decodeNvidiaBar(uint32_t barLow, uint32_t barHigh, uint64_t minAlign) noexcept;

/// @brief Check whether an `NV_PMC_BOOT_0` dword identifies `GK107` silicon.
/// @param boot0 Raw 32-bit register word from `kRegPmcBoot0`.
/// @return True when architecture and implementation bits match `GK107`.
/// @satisfies VICTORIOS-DRV-GK107GL-001-04
bool isGk107Boot0(uint32_t boot0) noexcept;

} // namespace gpu::nvidia::gk107gl
