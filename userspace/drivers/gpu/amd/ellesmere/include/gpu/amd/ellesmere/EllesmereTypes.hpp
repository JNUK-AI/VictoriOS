#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding `AMD` Ellesmere Polaris `GPU` driver interfaces.
namespace gpu::amd::ellesmere {

/// @brief `AMD` `PCI` vendor identifier.
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-01
inline constexpr uint16_t kAmdVendorId = 0x1002U;

/// @brief `AMD` Ellesmere RX 470/480/570/580 device identifier (`01:00.0`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-01
inline constexpr uint16_t kEllesmereDeviceId = 0x67DFU;

/// @brief `AMD` Polaris 11 sibling device identifier.
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-01
inline constexpr uint16_t kPolaris11DeviceId = 0x67EFU;

/// @brief `AMD` Polaris 20 sibling device identifier.
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-01
inline constexpr uint16_t kPolaris20XlDeviceId = 0x6FDFU;

/// @brief `BAR0` `VRAM` aperture size on host (`256 MB`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-01
inline constexpr uint64_t kBar0VramBytes = 0x10000000ULL;

/// @brief `BAR2` doorbell aperture size on host (`2 MB`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-01
inline constexpr uint64_t kBar2DoorbellBytes = 0x00200000ULL;

/// @brief `BAR5` `MMIO` register aperture size on host (`256 kB`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-01
inline constexpr uint32_t kBar5MmioBytes = 0x00040000U;

/// @brief `PCI` configuration offset for Vendor and Device identifiers.
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-02
inline constexpr uint8_t kPciRegVendorDevice = 0x00U;

/// @brief `PCI` configuration offset for Command and Status words.
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-02
inline constexpr uint8_t kPciRegCommandStatus = 0x04U;

/// @brief `PCI` configuration offset for Revision and Class Code.
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-02
inline constexpr uint8_t kPciRegClassRev = 0x08U;

/// @brief `PCI` configuration offset for `BAR0` low dword.
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-02
inline constexpr uint8_t kPciRegBar0Low = 0x10U;

/// @brief `PCI` configuration offset for `BAR2` low dword.
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-02
inline constexpr uint8_t kPciRegBar2Low = 0x18U;

/// @brief `PCI` configuration offset for `BAR5` dword.
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-02
inline constexpr uint8_t kPciRegBar5 = 0x24U;

/// @brief `PCI` configuration offset for Interrupt Line and Pin.
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-02
inline constexpr uint8_t kPciRegInterrupt = 0x3CU;

/// @brief `PCI` command mask enabling `MMIO` decoding and bus-master `DMA`.
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-02
inline constexpr uint32_t kPciCmdMemAndBusMaster = 0x00000006U;

/// @brief `SMC` indirect index register byte offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-01
inline constexpr uint32_t kRegSmcIndIndex0 = 0x0200U;

/// @brief `SMC` indirect data register byte offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-01
inline constexpr uint32_t kRegSmcIndData0 = 0x0204U;

/// @brief `SRBM` soft-reset register byte offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-01
inline constexpr uint32_t kRegSrbmSoftReset = 0x0E60U;

/// @brief `SRBM` graphics context selection register byte offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-05
inline constexpr uint32_t kRegSrbmGfxCntl = 0x0E44U;

/// @brief Compute `HQD` active enable register byte offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-05
inline constexpr uint32_t kRegCpHqdActive = 0xC900U;

/// @brief Compute `HQD` queue base address bits `[39:8]` register offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-05
inline constexpr uint32_t kRegCpHqdPqBase = 0xC934U;

/// @brief Compute `HQD` queue base address bits `[63:40]` register offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-05
inline constexpr uint32_t kRegCpHqdPqBaseHi = 0xC938U;

/// @brief Compute `HQD` queue read-pointer register byte offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-05
inline constexpr uint32_t kRegCpHqdPqRptr = 0xC93CU;

/// @brief Compute `HQD` doorbell control register byte offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-05
inline constexpr uint32_t kRegCpHqdPqDoorbellControl = 0xC950U;

/// @brief Compute `HQD` queue write-pointer register byte offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-05
inline constexpr uint32_t kRegCpHqdPqWptr = 0xC954U;

/// @brief Compute `HQD` queue control and size register byte offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-05
inline constexpr uint32_t kRegCpHqdPqControl = 0xC958U;

/// @brief Default dword offset of the `MEC` doorbell slot inside `BAR2`.
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-05
inline constexpr uint32_t kMecDoorbellDwordOffset = 0x20U;

/// @brief `SRBM` status register byte offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-01
inline constexpr uint32_t kRegSrbmStatus = 0x0E50U;

/// @brief `SRBM` soft-reset bit targeting `GFX`, `SDMA`, and `MEC`.
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-01
inline constexpr uint32_t kSrbmResetEngines = 0x00000034U;

/// @brief `GPUVM` context 0 page-table base register offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-01
inline constexpr uint32_t kRegVmCtx0PtBase = 0x1574U;

/// @brief Default bounded poll iteration limit.
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-01
inline constexpr uint32_t kDefaultPollLimit = 64U;

/// @brief Typed outcome codes returned by `EllesmereDriver` operations.
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-03
enum class EllesmereStatus : uint8_t {
    /// @brief Operation completed without error.
    Ok = 0U,
    /// @brief Caller supplied an invalid argument, offset, or handle.
    InvalidArgument = 1U,
    /// @brief Controller has not completed setup.
    NotReady = 2U,
    /// @brief Firmware `ROM` failed signature or bounds checks.
    InvalidVbios = 3U,
    /// @brief `VRAM` or ring space is exhausted.
    OutOfMemory = 4U,
    /// @brief Bounded polling limit expired waiting for hardware.
    Timeout = 5U,
};

/// @brief Fixed-size metadata record for a discovered `AMD` Ellesmere `GPU`.
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-03
struct EllesmereDeviceInfo {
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
    /// @brief Decoded 64-bit physical `BAR0` `VRAM` base address.
    uint64_t bar0VramPhys { 0ULL };
    /// @brief Decoded 64-bit physical `BAR2` doorbell base address.
    uint64_t bar2DoorbellPhys { 0ULL };
    /// @brief Decoded 32-bit physical `BAR5` `MMIO` base address.
    uint64_t bar5MmioPhys { 0ULL };
};

/// @brief Check whether a `PCI` vendor/device pair matches supported Polaris hardware.
/// @param vendorId 16-bit `PCI` vendor identifier.
/// @param deviceId 16-bit `PCI` device identifier.
/// @return True for Ellesmere and Polaris siblings.
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-04
bool isSupportedEllesmereId(uint16_t vendorId, uint16_t deviceId) noexcept;

/// @brief Check whether a `PCI` class word matches display controller (`0x030000` or `0x038000`).
/// @param classRev Raw 32-bit `PCI` class and revision dword.
/// @return True when class matches a `GPU` display controller.
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-04
bool isDisplayPciClass(uint32_t classRev) noexcept;

/// @brief Decode a 32-bit or 64-bit `MMIO` `BAR` pair with power-of-two alignment.
/// @param barLow Raw low `BAR` dword.
/// @param barHigh Raw high `BAR` dword (`0` for 32-bit `BAR5`).
/// @param minAlign Required byte alignment.
/// @return Valid physical base address, or zero when invalid or I/O-space.
/// @satisfies VICTORIOS-DRV-ELLESMERE-001-04
uint64_t decodeGpuBar(uint32_t barLow, uint32_t barHigh, uint64_t minAlign) noexcept;

} // namespace gpu::amd::ellesmere
