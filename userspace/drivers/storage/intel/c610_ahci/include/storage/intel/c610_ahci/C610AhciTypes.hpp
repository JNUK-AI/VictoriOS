#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding Intel C610/X99 and ICH9 `AHCI` storage driver interfaces.
namespace storage::intel::c610_ahci {

/// @brief Intel `PCI` vendor identifier.
/// @satisfies VICTORIOS-DRV-C610AHCI-001-01
inline constexpr uint16_t kIntelVendorId = 0x8086U;

/// @brief Intel C610/X99 sSATA `AHCI` device identifier (`00:11.4`).
/// @satisfies VICTORIOS-DRV-C610AHCI-001-01
inline constexpr uint16_t kC610SsataDeviceId = 0x8D62U;

/// @brief Intel C610/X99 primary `SATA` `AHCI` device identifier.
/// @satisfies VICTORIOS-DRV-C610AHCI-001-01
inline constexpr uint16_t kC610SataDeviceId = 0x8D02U;

/// @brief Intel ICH9 `AHCI` device identifier used by `QEMU`.
/// @satisfies VICTORIOS-DRV-C610AHCI-001-01
inline constexpr uint16_t kIch9AhciDeviceId = 0x2922U;

/// @brief Minimum `AHCI` `ABAR` aperture size in bytes (`2 kB`, 14 ports).
/// @satisfies VICTORIOS-DRV-C610AHCI-001-01
inline constexpr uint32_t kMinAbarBytes = 0x0800U;

/// @brief Standard `AHCI` `ABAR` aperture size in bytes (`4 kB`, 30 ports).
/// @satisfies VICTORIOS-DRV-C610AHCI-001-01
inline constexpr uint32_t kStdAbarBytes = 0x1000U;

/// @brief Maximum port count addressable inside a `2 kB` `ABAR` window.
/// @satisfies VICTORIOS-DRV-C610AHCI-001-01
inline constexpr uint8_t kMaxPorts2k = 14U;

/// @brief Maximum port count addressable inside a `4 kB` `ABAR` window.
/// @satisfies VICTORIOS-DRV-C610AHCI-001-01
inline constexpr uint8_t kMaxPorts4k = 30U;

/// @brief `PCI` configuration offset for Vendor and Device identifiers.
/// @satisfies VICTORIOS-DRV-C610AHCI-001-02
inline constexpr uint8_t kPciRegVendorDevice = 0x00U;

/// @brief `PCI` configuration offset for Command and Status words.
/// @satisfies VICTORIOS-DRV-C610AHCI-001-02
inline constexpr uint8_t kPciRegCommandStatus = 0x04U;

/// @brief `PCI` configuration offset for Revision and Class Code.
/// @satisfies VICTORIOS-DRV-C610AHCI-001-02
inline constexpr uint8_t kPciRegClassRev = 0x08U;

/// @brief `PCI` configuration offset for `ABAR` (`BAR5`).
/// @satisfies VICTORIOS-DRV-C610AHCI-001-02
inline constexpr uint8_t kPciRegBar5 = 0x24U;

/// @brief `PCI` configuration offset for Interrupt Line and Pin.
/// @satisfies VICTORIOS-DRV-C610AHCI-001-02
inline constexpr uint8_t kPciRegInterrupt = 0x3CU;

/// @brief `PCI` class code for mass storage `SATA` `AHCI` controllers.
/// @satisfies VICTORIOS-DRV-C610AHCI-001-02
inline constexpr uint32_t kPciClassSataAhci = 0x00010601U;

/// @brief `PCI` command register mask enabling `MMIO` and bus-master `DMA`.
/// @satisfies VICTORIOS-DRV-C610AHCI-001-02
inline constexpr uint32_t kPciCmdMemAndBusMaster = 0x00000006U;

/// @brief `HBA` register offset for Host Capabilities (`CAP`).
/// @satisfies VICTORIOS-DRV-C610AHCI-002-01
inline constexpr uint32_t kRegCap = 0x00U;

/// @brief `HBA` register offset for Global Host Control (`GHC`).
/// @satisfies VICTORIOS-DRV-C610AHCI-002-01
inline constexpr uint32_t kRegGhc = 0x04U;

/// @brief `HBA` register offset for Interrupt Status (`IS`).
/// @satisfies VICTORIOS-DRV-C610AHCI-002-01
inline constexpr uint32_t kRegIs = 0x08U;

/// @brief `HBA` register offset for Ports Implemented (`PI`).
/// @satisfies VICTORIOS-DRV-C610AHCI-002-01
inline constexpr uint32_t kRegPi = 0x0CU;

/// @brief `HBA` register offset for Extended Capabilities (`CAP2`).
/// @satisfies VICTORIOS-DRV-C610AHCI-002-01
inline constexpr uint32_t kRegCap2 = 0x24U;

/// @brief `HBA` register offset for `BIOS`/OS Handoff Control (`BOHC`).
/// @satisfies VICTORIOS-DRV-C610AHCI-002-01
inline constexpr uint32_t kRegBohc = 0x28U;

/// @brief `CAP` bit reporting 64-bit `DMA` addressing support (`S64A`).
/// @satisfies VICTORIOS-DRV-C610AHCI-002-02
inline constexpr uint32_t kCapS64a = 1U << 31U;

/// @brief `CAP2` bit indicating `BIOS`/OS handoff support (`BOH`).
/// @satisfies VICTORIOS-DRV-C610AHCI-002-02
inline constexpr uint32_t kCap2Boh = 1U << 0U;

/// @brief `BOHC` bit asserting `BIOS` ownership (`BOS`).
/// @satisfies VICTORIOS-DRV-C610AHCI-002-02
inline constexpr uint32_t kBohcBos = 1U << 0U;

/// @brief `BOHC` bit requesting OS ownership (`OOS`).
/// @satisfies VICTORIOS-DRV-C610AHCI-002-02
inline constexpr uint32_t kBohcOos = 1U << 1U;

/// @brief `BOHC` bit signalling `BIOS` busy during handoff (`BB`).
/// @satisfies VICTORIOS-DRV-C610AHCI-002-02
inline constexpr uint32_t kBohcBb = 1U << 4U;

/// @brief `GHC` bit enabling controller interrupts (`IE`).
/// @satisfies VICTORIOS-DRV-C610AHCI-002-02
inline constexpr uint32_t kGhcIe = 1U << 1U;

/// @brief `GHC` bit enabling `AHCI` operation (`AE`).
/// @satisfies VICTORIOS-DRV-C610AHCI-002-02
inline constexpr uint32_t kGhcAe = 1U << 31U;

/// @brief Base offset of the per-port `AHCI` register banks.
/// @satisfies VICTORIOS-DRV-C610AHCI-002-03
inline constexpr uint32_t kPortBase = 0x100U;

/// @brief Byte stride between consecutive `AHCI` port register banks.
/// @satisfies VICTORIOS-DRV-C610AHCI-002-03
inline constexpr uint32_t kPortStride = 0x80U;

/// @brief Default bounded polling limit for handoff and engine transitions.
/// @satisfies VICTORIOS-DRV-C610AHCI-002-03
inline constexpr uint32_t kDefaultPollLimit = 64U;

/// @brief Typed outcome codes returned by `C610AhciDriver` operations.
/// @satisfies VICTORIOS-DRV-C610AHCI-002-04
enum class AhciStatus : uint8_t {
    /// @brief Operation completed without error.
    Ok = 0U,
    /// @brief Caller supplied an invalid argument, `BDF`, or port index.
    InvalidArgument = 1U,
    /// @brief Controller has not completed initialisation.
    NotInitialized = 2U,
    /// @brief `DMA` physical buffer violates controller addressing bounds.
    DmaRangeError = 3U,
    /// @brief `BIOS`/OS handoff did not clear `BOS` within poll bounds.
    HandoffTimeout = 4U,
    /// @brief Hardware reported a task-file or engine error.
    HardwareError = 5U,
    /// @brief Bounded polling limit expired before hardware responded.
    Timeout = 6U,
};

/// @brief Fixed-size metadata record for a discovered Intel `AHCI` controller.
/// @satisfies VICTORIOS-DRV-C610AHCI-001-03
struct C610AhciDeviceInfo {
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
    /// @brief Decoded physical `ABAR` (`BAR5`) address.
    uint64_t abarPhys { 0ULL };
    /// @brief Mapped aperture size in bytes (`2 kB` or `4 kB`).
    uint32_t apertureBytes { kStdAbarBytes };
};

/// @brief Check whether a `PCI` vendor/device pair matches supported Intel `AHCI` hardware.
/// @param vendorId 16-bit `PCI` vendor identifier.
/// @param deviceId 16-bit `PCI` device identifier.
/// @return True for C610/X99 sSATA, C610/X99 SATA, or ICH9 AHCI.
/// @satisfies VICTORIOS-DRV-C610AHCI-001-04
bool isSupportedAhciId(uint16_t vendorId, uint16_t deviceId) noexcept;

/// @brief Compute the maximum port count addressable inside `apertureBytes`.
/// @param apertureBytes Mapped `ABAR` byte size.
/// @return Port capacity (`0`, `14`, or `30`).
/// @satisfies VICTORIOS-DRV-C610AHCI-001-04
uint8_t maxPortsForAperture(uint32_t apertureBytes) noexcept;

/// @brief Validate and decode a 32-bit `MMIO` `ABAR` (`BAR5`) register value.
/// @param rawBar5 Raw 32-bit `BAR5` register contents.
/// @return Page-aligned physical base address, or zero when invalid or I/O-space.
/// @satisfies VICTORIOS-DRV-C610AHCI-001-04
uint32_t decodeAbarBar5(uint32_t rawBar5) noexcept;

/// @brief Mask upper read/write-one-to-clear status bits before enabling `MMIO` and bus mastering.
/// @param rawCmdStatus Raw 32-bit `PCI` Command/Status dword.
/// @return Updated Command word with upper 16 status bits cleared.
/// @satisfies VICTORIOS-DRV-C610AHCI-001-04
uint32_t enableAhciCommandBits(uint32_t rawCmdStatus) noexcept;

/// @brief Validate whether `dmaPhys` covering `byteCount` bytes fits `CAP.S64A` bounds.
/// @param dmaPhys Physical base address of the contiguous `DMA` buffer.
/// @param byteCount Buffer length in bytes.
/// @param capReg Controller `CAP` register contents.
/// @return True when no wraparound occurs and addressing fits controller limits.
/// @satisfies VICTORIOS-DRV-C610AHCI-002-05
bool isDmaRangeValid(uint64_t dmaPhys, uint64_t byteCount, uint32_t capReg) noexcept;

/// @brief Compute a validated port register offset within `apertureBytes`.
/// @param portIndex Zero-based port index.
/// @param portReg Byte offset inside the `128 B` port bank.
/// @param apertureBytes Mapped `ABAR` byte size.
/// @param outOffset Receives the validated offset relative to `ABAR`.
/// @return True when the 4-byte access fits inside `apertureBytes`.
/// @satisfies VICTORIOS-DRV-C610AHCI-002-05
bool computePortRegOffset(uint8_t portIndex, uint32_t portReg, uint32_t apertureBytes, uint32_t& outOffset) noexcept;

/// @brief Classify a `BOHC` register snapshot during `BIOS`/OS ownership handoff.
/// @param bohcReg Current 32-bit `BOHC` register contents.
/// @return True when OS owns the controller cleanly (`BOS == 0` and `BB == 0`).
/// @satisfies VICTORIOS-DRV-C610AHCI-002-05
bool isBiosHandoffComplete(uint32_t bohcReg) noexcept;

} // namespace storage::intel::c610_ahci
