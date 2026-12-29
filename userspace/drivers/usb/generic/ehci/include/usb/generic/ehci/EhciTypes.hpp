#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding generic `USB` `EHCI` host controller driver interfaces.
namespace usb::generic::ehci {

/// @brief `PCI` class code triplet identifying a `USB` `EHCI` controller.
/// @satisfies VICTORIOS-DRV-EHCI-001-01
inline constexpr uint32_t kPciClassEhci = 0x000C0320U;

/// @brief Standard `EHCI` `BAR0` aperture size in bytes (`1 kB`).
/// @satisfies VICTORIOS-DRV-EHCI-001-01
inline constexpr uint32_t kEhciBar0Bytes = 0x0400U;

/// @brief `PCI` configuration offset for Vendor and Device identifiers.
/// @satisfies VICTORIOS-DRV-EHCI-001-02
inline constexpr uint8_t kPciRegVendorDevice = 0x00U;

/// @brief `PCI` configuration offset for Command and Status words.
/// @satisfies VICTORIOS-DRV-EHCI-001-02
inline constexpr uint8_t kPciRegCommandStatus = 0x04U;

/// @brief `PCI` configuration offset for Revision and Class Code.
/// @satisfies VICTORIOS-DRV-EHCI-001-02
inline constexpr uint8_t kPciRegClassRev = 0x08U;

/// @brief `PCI` configuration offset for `BAR0`.
/// @satisfies VICTORIOS-DRV-EHCI-001-02
inline constexpr uint8_t kPciRegBar0 = 0x10U;

/// @brief `PCI` configuration offset for Interrupt Line and Pin.
/// @satisfies VICTORIOS-DRV-EHCI-001-02
inline constexpr uint8_t kPciRegInterrupt = 0x3CU;

/// @brief `PCI` command mask enabling `MMIO` decoding and bus-master `DMA`.
/// @satisfies VICTORIOS-DRV-EHCI-001-02
inline constexpr uint32_t kPciCmdMemAndBusMaster = 0x00000006U;

/// @brief Capability register offset for `CAPLENGTH`.
/// @satisfies VICTORIOS-DRV-EHCI-002-01
inline constexpr uint32_t kCapRegCapLength = 0x00U;

/// @brief Capability register offset for `HCSPARAMS`.
/// @satisfies VICTORIOS-DRV-EHCI-002-01
inline constexpr uint32_t kCapRegHcsParams = 0x04U;

/// @brief Capability register offset for `HCCPARAMS`.
/// @satisfies VICTORIOS-DRV-EHCI-002-01
inline constexpr uint32_t kCapRegHccParams = 0x08U;

/// @brief Operational register offset for `USBCMD`.
/// @satisfies VICTORIOS-DRV-EHCI-002-01
inline constexpr uint32_t kOpRegUsbCmd = 0x00U;

/// @brief Operational register offset for `USBSTS`.
/// @satisfies VICTORIOS-DRV-EHCI-002-01
inline constexpr uint32_t kOpRegUsbSts = 0x04U;

/// @brief Operational register offset for `USBINTR`.
/// @satisfies VICTORIOS-DRV-EHCI-002-01
inline constexpr uint32_t kOpRegUsbIntr = 0x08U;

/// @brief Operational register offset for `CTRLDSSEGMENT`.
/// @satisfies VICTORIOS-DRV-EHCI-002-06
inline constexpr uint32_t kOpRegCtrlDsSeg = 0x10U;

/// @brief Operational register offset for `PERIODICLISTBASE`.
/// @satisfies VICTORIOS-DRV-EHCI-002-06
inline constexpr uint32_t kOpRegPeriodicBase = 0x14U;

/// @brief Operational register offset for `ASYNCLISTADDR`.
/// @satisfies VICTORIOS-DRV-EHCI-002-06
inline constexpr uint32_t kOpRegAsyncList = 0x18U;

/// @brief Operational register offset for `CONFIGFLAG`.
/// @satisfies VICTORIOS-DRV-EHCI-002-06
inline constexpr uint32_t kOpRegConfigFlag = 0x40U;

/// @brief Operational register base offset for `PORTSC` entries.
/// @satisfies VICTORIOS-DRV-EHCI-002-06
inline constexpr uint32_t kOpRegPortBase = 0x44U;

/// @brief `USBCMD` Run/Stop bit (`RS`).
/// @satisfies VICTORIOS-DRV-EHCI-002-02
inline constexpr uint32_t kCmdRunStop = 1U << 0U;

/// @brief `USBCMD` Host Controller Reset bit (`HCRESET`).
/// @satisfies VICTORIOS-DRV-EHCI-002-02
inline constexpr uint32_t kCmdHcReset = 1U << 1U;

/// @brief `USBCMD` Periodic Schedule Enable bit.
/// @satisfies VICTORIOS-DRV-EHCI-002-02
inline constexpr uint32_t kCmdPeriodicEn = 1U << 4U;

/// @brief `USBCMD` Asynchronous Schedule Enable bit.
/// @satisfies VICTORIOS-DRV-EHCI-002-02
inline constexpr uint32_t kCmdAsyncEn = 1U << 5U;

/// @brief `USBSTS` USB interrupt status bit.
/// @satisfies VICTORIOS-DRV-EHCI-002-02
inline constexpr uint32_t kStsUsbInt = 1U << 0U;

/// @brief `USBSTS` USB error interrupt bit.
/// @satisfies VICTORIOS-DRV-EHCI-002-02
inline constexpr uint32_t kStsUsbErr = 1U << 1U;

/// @brief `USBSTS` Host Controller Halted bit (`HCHalted`).
/// @satisfies VICTORIOS-DRV-EHCI-002-02
inline constexpr uint32_t kStsHalted = 1U << 12U;

/// @brief `HCCPARAMS` 64-bit addressing capability bit.
/// @satisfies VICTORIOS-DRV-EHCI-002-02
inline constexpr uint32_t kHcc64Bit = 1U << 0U;

/// @brief `USBLEGSUP` `BIOS`-owned semaphore bit (`bit 16`).
/// @satisfies VICTORIOS-DRV-EHCI-002-07
inline constexpr uint32_t kLegSupBiosOwned = 1U << 16U;

/// @brief `USBLEGSUP` OS-owned semaphore bit (`bit 24`).
/// @satisfies VICTORIOS-DRV-EHCI-002-07
inline constexpr uint32_t kLegSupOsOwned = 1U << 24U;

/// @brief `PORTSC` mask clearing read/write-one-to-clear change bits.
/// @satisfies VICTORIOS-DRV-EHCI-002-07
inline constexpr uint32_t kPortscChangeMask = 0x0000002AU;

/// @brief `PORTSC` Port Reset bit.
/// @satisfies VICTORIOS-DRV-EHCI-002-07
inline constexpr uint32_t kPortscReset = 1U << 8U;

/// @brief `QTD` token Active bit (`bit 7`).
/// @satisfies VICTORIOS-DRV-EHCI-002-07
inline constexpr uint32_t kQtdTokenActive = 1U << 7U;

/// @brief `QTD` token Halted error bit (`bit 6`).
/// @satisfies VICTORIOS-DRV-EHCI-002-07
inline constexpr uint32_t kQtdTokenHalted = 1U << 6U;

/// @brief Contiguous `DMA` pool byte size holding periodic list, `QH`, and `QTD` (`8 kB`).
/// @satisfies VICTORIOS-DRV-EHCI-002-07
inline constexpr size_t kEhciDmaBytes = 8192U;

/// @brief Default bounded poll iteration limit.
/// @satisfies VICTORIOS-DRV-EHCI-002-07
inline constexpr uint32_t kDefaultPollLimit = 64U;

/// @brief Packed 32-byte `EHCI` Queue Element Transfer Descriptor (`QTD`).
/// @satisfies VICTORIOS-DRV-EHCI-002-03
struct [[gnu::packed]] EhciQtd {
    /// @brief Link pointer to next `QTD`.
    uint32_t nextQtd { 1U };
    /// @brief Alternate link pointer on short packet.
    uint32_t altNextQtd { 1U };
    /// @brief Status, PID, toggle, and byte count token.
    uint32_t token { 0U };
    /// @brief Five 4 kB page buffer pointers.
    uint32_t buffer[5] {};
};

static_assert(sizeof(EhciQtd) == 32U, "EhciQtd must be 32 bytes");

/// @brief Packed 48-byte `EHCI` Queue Head (`QH`).
/// @satisfies VICTORIOS-DRV-EHCI-002-03
struct [[gnu::packed]] EhciQh {
    /// @brief Horizontal link pointer to next queue head.
    uint32_t horizLink { 0U };
    /// @brief Endpoint characteristics word.
    uint32_t epChars { 0U };
    /// @brief Endpoint capabilities word.
    uint32_t epCaps { 0U };
    /// @brief Current `QTD` pointer.
    uint32_t curQtd { 0U };
    /// @brief Link pointer to next `QTD`.
    uint32_t nextQtd { 1U };
    /// @brief Alternate link pointer.
    uint32_t altNextQtd { 1U };
    /// @brief Overlay token field.
    uint32_t token { 0U };
    /// @brief Overlay buffer pointers.
    uint32_t buffer[5] {};
};

static_assert(sizeof(EhciQh) == 48U, "EhciQh must be 48 bytes");

/// @brief Typed outcome codes returned by `EhciDriver` operations.
/// @satisfies VICTORIOS-DRV-EHCI-002-04
enum class EhciStatus : uint8_t {
    /// @brief Operation completed without error.
    Ok = 0U,
    /// @brief Caller supplied an invalid argument or port index.
    InvalidArgument = 1U,
    /// @brief Controller has not completed initialisation.
    NotInitialized = 2U,
    /// @brief `DMA` pool failed alignment or 64-bit addressing checks.
    DmaLayoutError = 3U,
    /// @brief Bounded polling limit expired waiting for hardware.
    Timeout = 4U,
    /// @brief Transfer halted with a `QTD` error status bit.
    TransferError = 5U,
};

/// @brief Fixed-size metadata record for a discovered `EHCI` controller.
/// @satisfies VICTORIOS-DRV-EHCI-001-03
struct EhciDeviceInfo {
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
    /// @brief Decoded physical `BAR0` address.
    uint64_t bar0Phys { 0ULL };
};

/// @brief Check whether a `PCI` class word matches `USB` `EHCI` (`0x0C0320`).
/// @param classRev Raw 32-bit `PCI` class and revision dword.
/// @return True when class, subclass, and programming interface match `EHCI`.
/// @satisfies VICTORIOS-DRV-EHCI-001-04
bool isEhciPciClass(uint32_t classRev) noexcept;

/// @brief Validate and decode a 32-bit `EHCI` `BAR0` register (`1 kB` aligned).
/// @param rawBar0 Raw 32-bit `BAR0` contents.
/// @return Valid physical base address, or zero when invalid or I/O-space.
/// @satisfies VICTORIOS-DRV-EHCI-001-04
uint32_t decodeEhciBar0(uint32_t rawBar0) noexcept;

/// @brief Mask read/write-one-to-clear change bits before writing back `PORTSC`.
/// @param rawPortsc Captured 32-bit `PORTSC` value.
/// @return Safe `PORTSC` word with change bits cleared.
/// @satisfies VICTORIOS-DRV-EHCI-002-05
uint32_t sanitiseEhciPortsc(uint32_t rawPortsc) noexcept;

/// @brief Extract the `EECP` extended capability offset from `HCCPARAMS`.
/// @param hccParams Raw 32-bit `HCCPARAMS` register word.
/// @return Byte offset (`>= 0x40U`), or zero when absent.
/// @satisfies VICTORIOS-DRV-EHCI-002-05
uint8_t extractEhciEecpOffset(uint32_t hccParams) noexcept;

/// @brief Validate `EHCI` `DMA` pool alignment (`4 kB`), size, and 64-bit capability.
/// @param dmaPhys Physical base address of the contiguous `DMA` pool.
/// @param byteCount Pool length in bytes.
/// @param hccParams Controller `HCCPARAMS` register contents.
/// @return True when the layout is valid and addressable.
/// @satisfies VICTORIOS-DRV-EHCI-002-05
bool isValidEhciDma(uint64_t dmaPhys, size_t byteCount, uint32_t hccParams) noexcept;

} // namespace usb::generic::ehci
