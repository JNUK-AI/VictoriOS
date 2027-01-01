#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding generic `USB` `XHCI` host controller driver interfaces.
namespace usb::generic::xhci {

/// @brief `PCI` class code triplet identifying a `USB` `XHCI` controller.
/// @satisfies VICTORIOS-DRV-XHCI-001-01
inline constexpr uint32_t kPciClassXhci = 0x000C0330U;

/// @brief Intel `PCI` vendor identifier.
/// @satisfies VICTORIOS-DRV-XHCI-001-01
inline constexpr uint16_t kIntelVendorId = 0x8086U;

/// @brief Intel C610/X99 `XHCI` device identifier (`00:14.0`).
/// @satisfies VICTORIOS-DRV-XHCI-001-01
inline constexpr uint16_t kC610XhciDeviceId = 0x8D31U;

/// @brief Standard `XHCI` `BAR0` aperture size in bytes (`64 kB`).
/// @satisfies VICTORIOS-DRV-XHCI-001-01
inline constexpr uint32_t kXhciBar0Bytes = 0x10000U;

/// @brief `PCI` configuration offset for Vendor and Device identifiers.
/// @satisfies VICTORIOS-DRV-XHCI-001-02
inline constexpr uint8_t kPciRegVendorDevice = 0x00U;

/// @brief `PCI` configuration offset for Command and Status words.
/// @satisfies VICTORIOS-DRV-XHCI-001-02
inline constexpr uint8_t kPciRegCommandStatus = 0x04U;

/// @brief `PCI` configuration offset for Revision and Class Code.
/// @satisfies VICTORIOS-DRV-XHCI-001-02
inline constexpr uint8_t kPciRegClassRev = 0x08U;

/// @brief `PCI` configuration offset for `BAR0` low dword.
/// @satisfies VICTORIOS-DRV-XHCI-001-02
inline constexpr uint8_t kPciRegBar0Low = 0x10U;

/// @brief `PCI` configuration offset for `BAR0` high dword.
/// @satisfies VICTORIOS-DRV-XHCI-001-02
inline constexpr uint8_t kPciRegBar0High = 0x14U;

/// @brief `PCI` configuration offset for Interrupt Line and Pin.
/// @satisfies VICTORIOS-DRV-XHCI-001-02
inline constexpr uint8_t kPciRegInterrupt = 0x3CU;

/// @brief Intel Wellsburg `USB` 2.0 port routing register offset (`XUSB2PR`).
/// @satisfies VICTORIOS-DRV-XHCI-001-02
inline constexpr uint8_t kIntelRegXusb2Pr = 0xD0U;

/// @brief Intel Wellsburg `USB` 3.0 super-speed enable register offset (`USB3PSSEN`).
/// @satisfies VICTORIOS-DRV-XHCI-001-02
inline constexpr uint8_t kIntelRegUsb3Pssen = 0xD8U;

/// @brief `PCI` command mask enabling `MMIO` decoding and bus-master `DMA`.
/// @satisfies VICTORIOS-DRV-XHCI-001-02
inline constexpr uint32_t kPciCmdMemAndBusMaster = 0x00000006U;

/// @brief Capability register offset for `CAPLENGTH`.
/// @satisfies VICTORIOS-DRV-XHCI-002-01
inline constexpr uint32_t kCapRegCapLength = 0x00U;

/// @brief Capability register offset for `HCSPARAMS1`.
/// @satisfies VICTORIOS-DRV-XHCI-002-01
inline constexpr uint32_t kCapRegHcsParams1 = 0x04U;

/// @brief Capability register offset for `HCSPARAMS2`.
/// @satisfies VICTORIOS-DRV-XHCI-002-08
inline constexpr uint32_t kCapRegHcsParams2 = 0x08U;

/// @brief Capability register offset for `HCCPARAMS1`.
/// @satisfies VICTORIOS-DRV-XHCI-002-01
inline constexpr uint32_t kCapRegHccParams1 = 0x10U;

/// @brief Capability register offset for `DBOFF`.
/// @satisfies VICTORIOS-DRV-XHCI-002-01
inline constexpr uint32_t kCapRegDboff = 0x14U;

/// @brief Capability register offset for `RTSOFF`.
/// @satisfies VICTORIOS-DRV-XHCI-002-01
inline constexpr uint32_t kCapRegRtsoff = 0x18U;

/// @brief Operational register offset for `USBCMD`.
/// @satisfies VICTORIOS-DRV-XHCI-002-01
inline constexpr uint32_t kOpRegUsbCmd = 0x00U;

/// @brief Operational register offset for `USBSTS`.
/// @satisfies VICTORIOS-DRV-XHCI-002-01
inline constexpr uint32_t kOpRegUsbSts = 0x04U;

/// @brief Operational register offset for `CRCR` low dword.
/// @satisfies VICTORIOS-DRV-XHCI-002-01
inline constexpr uint32_t kOpRegCrcrLow = 0x18U;

/// @brief Operational register offset for `CRCR` high dword.
/// @satisfies VICTORIOS-DRV-XHCI-002-01
inline constexpr uint32_t kOpRegCrcrHigh = 0x1CU;

/// @brief Operational register offset for `DCBAAP` low dword.
/// @satisfies VICTORIOS-DRV-XHCI-002-01
inline constexpr uint32_t kOpRegDcbaapLow = 0x30U;

/// @brief Operational register offset for `DCBAAP` high dword.
/// @satisfies VICTORIOS-DRV-XHCI-002-06
inline constexpr uint32_t kOpRegDcbaapHigh = 0x34U;

/// @brief Operational register offset for `CONFIG`.
/// @satisfies VICTORIOS-DRV-XHCI-002-06
inline constexpr uint32_t kOpRegConfig = 0x38U;

/// @brief Operational base offset of port register set 0 (`PORTSC`).
/// @satisfies VICTORIOS-DRV-XHCI-002-06
inline constexpr uint32_t kOpRegPortBase = 0x400U;

/// @brief Byte stride between consecutive `XHCI` port register sets.
/// @satisfies VICTORIOS-DRV-XHCI-002-06
inline constexpr uint32_t kOpPortStride = 0x10U;

/// @brief Runtime interrupter 0 register offset for `ERST` size (`ERSTSZ`).
/// @satisfies VICTORIOS-DRV-XHCI-002-06
inline constexpr uint32_t kRtRegErstsz0 = 0x28U;

/// @brief Runtime interrupter 0 register offset for `ERSTBA` low dword.
/// @satisfies VICTORIOS-DRV-XHCI-002-06
inline constexpr uint32_t kRtRegErstbaLow0 = 0x30U;

/// @brief Runtime interrupter 0 register offset for `ERSTBA` high dword.
/// @satisfies VICTORIOS-DRV-XHCI-002-06
inline constexpr uint32_t kRtRegErstbaHigh0 = 0x34U;

/// @brief Runtime interrupter 0 register offset for `ERDP` low dword.
/// @satisfies VICTORIOS-DRV-XHCI-002-06
inline constexpr uint32_t kRtRegErdpLow0 = 0x38U;

/// @brief Runtime interrupter 0 register offset for `ERDP` high dword.
/// @satisfies VICTORIOS-DRV-XHCI-002-06
inline constexpr uint32_t kRtRegErdpHigh0 = 0x3CU;

/// @brief `USBCMD` Run/Stop bit (`R/S`).
/// @satisfies VICTORIOS-DRV-XHCI-002-02
inline constexpr uint32_t kCmdRunStop = 1U << 0U;

/// @brief `USBCMD` Host Controller Reset bit (`HCRST`).
/// @satisfies VICTORIOS-DRV-XHCI-002-02
inline constexpr uint32_t kCmdHcReset = 1U << 1U;

/// @brief `USBCMD` Interrupter Enable bit (`INTE`).
/// @satisfies VICTORIOS-DRV-XHCI-002-02
inline constexpr uint32_t kCmdInte = 1U << 2U;

/// @brief `USBSTS` Host Controller Halted bit (`HCH`).
/// @satisfies VICTORIOS-DRV-XHCI-002-02
inline constexpr uint32_t kStsHalted = 1U << 0U;

/// @brief `USBSTS` Event Interrupt bit (`EINT`).
/// @satisfies VICTORIOS-DRV-XHCI-002-02
inline constexpr uint32_t kStsEint = 1U << 3U;

/// @brief `USBSTS` Controller Not Ready bit (`CNR`).
/// @satisfies VICTORIOS-DRV-XHCI-002-02
inline constexpr uint32_t kStsCnr = 1U << 11U;

/// @brief `HCCPARAMS1` 64-bit addressing capability bit (`AC64`).
/// @satisfies VICTORIOS-DRV-XHCI-002-02
inline constexpr uint32_t kHccAc64 = 1U << 0U;

/// @brief `PORTSC` Port Reset bit (`PR`).
/// @satisfies VICTORIOS-DRV-XHCI-002-07
inline constexpr uint32_t kPortscReset = 1U << 4U;

/// @brief `PORTSC` mask clearing read/write-one-to-clear change bits and `PED`.
/// @satisfies VICTORIOS-DRV-XHCI-002-07
inline constexpr uint32_t kPortscPreserveMask = 0x0E01C3E1U;

/// @brief `TRB` type code identifying a Link `TRB`.
/// @satisfies VICTORIOS-DRV-XHCI-002-07
inline constexpr uint32_t kTrbTypeLink = 6U;

/// @brief `TRB` type code identifying a Command Completion Event `TRB`.
/// @satisfies VICTORIOS-DRV-XHCI-002-08
inline constexpr uint32_t kTrbTypeCmdCompletion = 33U;

/// @brief `TRB` ring capacity including the trailing Link `TRB`.
/// @satisfies VICTORIOS-DRV-XHCI-002-07
inline constexpr size_t kRingTrbCount = 16U;

/// @brief Maximum unconsumed command `TRB` entries permitted (excludes Link `TRB`).
/// @satisfies VICTORIOS-DRV-XHCI-002-08
inline constexpr size_t kMaxInFlightCmds = kRingTrbCount - 1U;

/// @brief Byte offset of the Command Ring inside the `4 kB` `DMA` pool.
/// @satisfies VICTORIOS-DRV-XHCI-002-07
inline constexpr size_t kCmdRingOffset = 0x0400U;

/// @brief Maximum device slots fitting inside the `1 kB` `DCBAA` before the Command Ring (`127`).
/// @satisfies VICTORIOS-DRV-XHCI-002-09
inline constexpr uint8_t kMaxDcbaaSlots = static_cast<uint8_t>((kCmdRingOffset / sizeof(uint64_t)) - 1U);

/// @brief Minimum operational/runtime register window size (`IR0` ends at `+0x40`).
/// @satisfies VICTORIOS-DRV-XHCI-002-09
inline constexpr uint32_t kXhciMinWindowBytes = 0x40U;

/// @brief Contiguous `DMA` pool byte size covering `DCBAA`, `ERST`, and rings (`4 kB`).
/// @satisfies VICTORIOS-DRV-XHCI-002-07
inline constexpr size_t kXhciDmaBytes = 4096U;

/// @brief Default bounded poll iteration limit.
/// @satisfies VICTORIOS-DRV-XHCI-002-07
inline constexpr uint32_t kDefaultPollLimit = 64U;

/// @brief Packed 16-byte `XHCI` Transfer Request Block (`TRB`).
/// @satisfies VICTORIOS-DRV-XHCI-002-03
struct [[gnu::packed]] XhciTrb {
    /// @brief Lower 32 bits of the parameter or buffer pointer.
    uint32_t paramLow { 0U };
    /// @brief Upper 32 bits of the parameter or buffer pointer.
    uint32_t paramHigh { 0U };
    /// @brief Transfer length or completion status word.
    uint32_t status { 0U };
    /// @brief Cycle bit, `TRB` type, and control flags.
    uint32_t control { 0U };
};

static_assert(sizeof(XhciTrb) == 16U, "XhciTrb must be 16 bytes");

/// @brief Packed 16-byte `XHCI` Event Ring Segment Table (`ERST`) entry.
/// @satisfies VICTORIOS-DRV-XHCI-002-03
struct [[gnu::packed]] XhciErstEntry {
    /// @brief 64-bit aligned physical base address of the event ring segment.
    uint64_t segmentBase { 0ULL };
    /// @brief Number of `TRB` entries in the segment.
    uint16_t segmentSize { 0U };
    /// @brief Reserved padding bytes.
    uint16_t reserved0 { 0U };
    /// @brief Reserved padding dword.
    uint32_t reserved1 { 0U };
};

static_assert(sizeof(XhciErstEntry) == 16U, "XhciErstEntry must be 16 bytes");

/// @brief Typed outcome codes returned by `XhciDriver` operations.
/// @satisfies VICTORIOS-DRV-XHCI-002-04
enum class XhciStatus : uint8_t {
    /// @brief Operation completed without error.
    Ok = 0U,
    /// @brief Caller supplied an invalid argument or port index.
    InvalidArgument = 1U,
    /// @brief Controller has not completed initialisation.
    NotInitialized = 2U,
    /// @brief `DMA` pool failed alignment, overflow, or `AC64` checks.
    DmaLayoutError = 3U,
    /// @brief Bounded polling limit expired waiting for hardware.
    Timeout = 4U,
    /// @brief No completed event `TRB` is currently available.
    WouldBlock = 5U,
    /// @brief Command ring capacity is saturated by unconsumed commands.
    RingFull = 6U,
};

/// @brief Caller-provided scratchpad array and page pool backing `DCBAA[0]`.
/// @satisfies VICTORIOS-DRV-XHCI-002-08
struct XhciScratchpadPool {
    /// @brief Virtual address of the `64`-byte aligned scratchpad pointer array.
    uint8_t* arrayVirt { nullptr };
    /// @brief Physical address of the scratchpad pointer array.
    uint64_t arrayPhys { 0ULL };
    /// @brief Virtual address of contiguous `4 kB` aligned scratchpad pages.
    uint8_t* pagesVirt { nullptr };
    /// @brief Physical address of contiguous `4 kB` aligned scratchpad pages.
    uint64_t pagesPhys { 0ULL };
    /// @brief Number of allocated `4 kB` scratchpad pages in the pool.
    uint16_t pageCount { 0U };
};

/// @brief Fixed-size metadata record for a discovered `XHCI` controller.
/// @satisfies VICTORIOS-DRV-XHCI-001-03
struct XhciDeviceInfo {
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
    /// @brief Decoded 64-bit physical `BAR0` address.
    uint64_t bar0Phys { 0ULL };
};

/// @brief Check whether a `PCI` class word matches `USB` `XHCI` (`0x0C0330`).
/// @param classRev Raw 32-bit `PCI` class and revision dword.
/// @return True when class, subclass, and programming interface match `XHCI`.
/// @satisfies VICTORIOS-DRV-XHCI-001-04
bool isXhciPciClass(uint32_t classRev) noexcept;

/// @brief Decode a 32-bit or 64-bit `MMIO` `BAR0` pair with `64 kB` alignment checks.
/// @param barLow Raw `BAR0` low dword.
/// @param barHigh Raw `BAR0` high dword.
/// @return Valid physical base address, or zero when invalid or I/O-space.
/// @satisfies VICTORIOS-DRV-XHCI-001-04
uint64_t decodeXhciBar0(uint32_t barLow, uint32_t barHigh) noexcept;

/// @brief Mask change bits and `PED` before writing back a `PORTSC` register.
/// @param rawPortsc Captured 32-bit `PORTSC` value.
/// @return Safe `PORTSC` value that preserves port enable and avoids clearing status.
/// @satisfies VICTORIOS-DRV-XHCI-002-05
uint32_t sanitisePortscWrite(uint32_t rawPortsc) noexcept;

/// @brief Validate `XHCI` `DMA` pool alignment (`64 B`), bounds, and `AC64` support.
/// @param dmaPhys Physical base address of the contiguous `DMA` pool.
/// @param byteCount Byte length of the pool.
/// @param hccParams1 Controller `HCCPARAMS1` register contents.
/// @return True when the layout is valid and addressable.
/// @satisfies VICTORIOS-DRV-XHCI-002-05
bool validateXhciDmaLayout(uint64_t dmaPhys, size_t byteCount, uint32_t hccParams1) noexcept;

/// @brief Decode and bound the maximum device slots reported by `HCSPARAMS1`.
/// @param hcsParams1 Raw `HCSPARAMS1` register word.
/// @return Slot count clamped to `[0..127]` fitting inside `DCBAA`.
/// @satisfies VICTORIOS-DRV-XHCI-002-05
uint8_t decodeMaxSlots(uint32_t hcsParams1) noexcept;

/// @brief Validate `CAPLENGTH`, `RTSOFF`, and `DBOFF` strictly inside `kXhciBar0Bytes`.
/// @param rawCapLen Raw `CAPLENGTH` register word.
/// @param rawRtsoff Raw `RTSOFF` register word.
/// @param rawDboff Raw `DBOFF` register word.
/// @param maxSlots Validated slot count in `[1..kMaxDcbaaSlots]`.
/// @return True when operational, runtime, and doorbell windows are aligned and in bounds.
/// @satisfies VICTORIOS-DRV-XHCI-002-09
bool validateXhciMmioOffsets(uint32_t rawCapLen, uint32_t rawRtsoff, uint32_t rawDboff, uint8_t maxSlots) noexcept;

/// @brief Decode and bound the maximum root ports fitting inside the `64 kB` aperture.
/// @param hcsParams1 Raw `HCSPARAMS1` register word.
/// @param opBase Operational register base offset from `CAPLENGTH`.
/// @return Bounded port count fitting inside `kXhciBar0Bytes`.
/// @satisfies VICTORIOS-DRV-XHCI-002-05
uint8_t decodeMaxPorts(uint32_t hcsParams1, uint32_t opBase) noexcept;

/// @brief Decode maximum scratchpad buffer count from `HCSPARAMS2`.
/// @param hcsParams2 Raw `HCSPARAMS2` register word.
/// @return Combined `10`-bit scratchpad count (`MaxScratchpadBufsHi:Lo`).
/// @satisfies VICTORIOS-DRV-XHCI-002-08
uint16_t decodeMaxScratchpadBuffers(uint32_t hcsParams2) noexcept;

/// @brief Validate caller-supplied scratchpad pool alignment, capacity, and `AC64` bounds.
/// @param pool Candidate scratchpad array and page backing descriptor.
/// @param requiredCount Required count decoded from `HCSPARAMS2`.
/// @param hccParams1 Raw `HCCPARAMS1` register word.
/// @return True when zero scratchpads are required or `pool` satisfies every bound.
/// @satisfies VICTORIOS-DRV-XHCI-002-08
bool validateScratchpadPool(const XhciScratchpadPool& pool, uint16_t requiredCount, uint32_t hccParams1) noexcept;

} // namespace usb::generic::xhci
