#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding Intel `I210` Gigabit Ethernet driver interfaces.
namespace net::intel::i210 {

/// @brief Intel `PCI` vendor identifier.
/// @satisfies VICTORIOS-DRV-I210-001-01
inline constexpr uint16_t kIntelVendorId = 0x8086U;

/// @brief Intel `I210` copper Gigabit Ethernet device identifier (`05:00.0`, `06:00.0`).
/// @satisfies VICTORIOS-DRV-I210-001-01
inline constexpr uint16_t kI210DeviceId = 0x1533U;

/// @brief Intel `I211` Gigabit Ethernet device identifier.
/// @satisfies VICTORIOS-DRV-I210-001-01
inline constexpr uint16_t kI211DeviceId = 0x1539U;

/// @brief Intel `82576` Gigabit Ethernet identifier used by `QEMU` `igb`.
/// @satisfies VICTORIOS-DRV-I210-001-01
inline constexpr uint16_t kIgb82576DeviceId = 0x10C9U;

/// @brief Minimum `I210` `BAR0` `MMIO` aperture size in bytes (`128 kB`).
/// @satisfies VICTORIOS-DRV-I210-001-01
inline constexpr uint32_t kMinBar0Bytes = 0x20000U;

/// @brief Default `I210` `BAR0` `MMIO` aperture size on host (`512 kB`).
/// @satisfies VICTORIOS-DRV-I210-001-01
inline constexpr uint32_t kDefaultBar0Bytes = 0x80000U;

/// @brief `I210` `BAR3` `MSIX` table aperture size in bytes (`16 kB`).
/// @satisfies VICTORIOS-DRV-I210-001-01
inline constexpr uint32_t kBar3MsixBytes = 0x4000U;

/// @brief `PCI` configuration offset for Vendor and Device identifiers.
/// @satisfies VICTORIOS-DRV-I210-001-02
inline constexpr uint8_t kPciRegVendorDevice = 0x00U;

/// @brief `PCI` configuration offset for Command and Status words.
/// @satisfies VICTORIOS-DRV-I210-001-02
inline constexpr uint8_t kPciRegCommandStatus = 0x04U;

/// @brief `PCI` configuration offset for `BAR0`.
/// @satisfies VICTORIOS-DRV-I210-001-02
inline constexpr uint8_t kPciRegBar0 = 0x10U;

/// @brief `PCI` configuration offset for `BAR3`.
/// @satisfies VICTORIOS-DRV-I210-001-02
inline constexpr uint8_t kPciRegBar3 = 0x1CU;

/// @brief `PCI` configuration offset for Interrupt Line and Pin.
/// @satisfies VICTORIOS-DRV-I210-001-02
inline constexpr uint8_t kPciRegInterrupt = 0x3CU;

/// @brief `PCI` command mask enabling `MMIO` decoding and bus-master `DMA`.
/// @satisfies VICTORIOS-DRV-I210-001-02
inline constexpr uint32_t kPciCmdMemAndBusMaster = 0x00000006U;

/// @brief Device Control register (`CTRL`) offset.
/// @satisfies VICTORIOS-DRV-I210-002-01
inline constexpr uint32_t kRegCtrl = 0x00000U;

/// @brief Device Status register (`STATUS`) offset.
/// @satisfies VICTORIOS-DRV-I210-002-01
inline constexpr uint32_t kRegStatus = 0x00008U;

/// @brief Non-volatile memory control register (`EECD`) offset.
/// @satisfies VICTORIOS-DRV-I210-002-01
inline constexpr uint32_t kRegEecd = 0x00010U;

/// @brief Flash/shadow read register (`EERD`) offset.
/// @satisfies VICTORIOS-DRV-I210-002-01
inline constexpr uint32_t kRegEerd = 0x00014U;

/// @brief Extended Device Control register (`CTRL_EXT`) offset.
/// @satisfies VICTORIOS-DRV-I210-002-01
inline constexpr uint32_t kRegCtrlExt = 0x00018U;

/// @brief PHY management register (`MDIC`) offset.
/// @satisfies VICTORIOS-DRV-I210-002-01
inline constexpr uint32_t kRegMdic = 0x00020U;

/// @brief Extended Interrupt Cause Read register (`EICR`, `I210` datasheet §8.8.1).
/// @satisfies VICTORIOS-DRV-I210-002-06
inline constexpr uint32_t kRegEicr = 0x01580U;

/// @brief Legacy Interrupt Cause Read register (`ICR`, `I210` datasheet §8.8.1).
/// @satisfies VICTORIOS-DRV-I210-002-01
inline constexpr uint32_t kRegIcr = 0x01500U;

/// @brief Legacy Interrupt Mask Set register (`IMS`, `I210` datasheet §8.8.1).
/// @satisfies VICTORIOS-DRV-I210-002-01
inline constexpr uint32_t kRegIms = 0x01508U;

/// @brief Legacy Interrupt Mask Clear register (`IMC`, `I210` datasheet §8.8.1).
/// @satisfies VICTORIOS-DRV-I210-002-01
inline constexpr uint32_t kRegImc = 0x0150CU;

/// @brief Receive Control register (`RCTL`) offset.
/// @satisfies VICTORIOS-DRV-I210-002-01
inline constexpr uint32_t kRegRctl = 0x00100U;

/// @brief Transmit Control register (`TCTL`) offset.
/// @satisfies VICTORIOS-DRV-I210-002-07
inline constexpr uint32_t kRegTctl = 0x00400U;

/// @brief General Purpose Interrupt Enable register (`GPIE`) offset.
/// @satisfies VICTORIOS-DRV-I210-002-06
inline constexpr uint32_t kRegGpie = 0x01514U;

/// @brief Extended Interrupt Mask Set register (`EIMS`) offset.
/// @satisfies VICTORIOS-DRV-I210-002-06
inline constexpr uint32_t kRegEims = 0x01524U;

/// @brief Extended Interrupt Mask Clear register (`EIMC`) offset.
/// @satisfies VICTORIOS-DRV-I210-002-06
inline constexpr uint32_t kRegEimc = 0x01528U;

/// @brief Receive Address Low register zero (`RAL`) offset.
/// @satisfies VICTORIOS-DRV-I210-002-06
inline constexpr uint32_t kRegRal0 = 0x05400U;

/// @brief Receive Address High register zero (`RAH`) offset.
/// @satisfies VICTORIOS-DRV-I210-002-06
inline constexpr uint32_t kRegRah0 = 0x05404U;

/// @brief `RX` queue 0 descriptor base low offset (`RDBAL0`).
/// @satisfies VICTORIOS-DRV-I210-002-06
inline constexpr uint32_t kRegRdbal0 = 0x0C000U;

/// @brief `RX` queue 0 descriptor base high offset (`RDBAH0`).
/// @satisfies VICTORIOS-DRV-I210-002-06
inline constexpr uint32_t kRegRdbah0 = 0x0C004U;

/// @brief `RX` queue 0 descriptor length offset (`RDLEN0`).
/// @satisfies VICTORIOS-DRV-I210-002-06
inline constexpr uint32_t kRegRdlen0 = 0x0C008U;

/// @brief `RX` queue 0 descriptor head offset (`RDH0`).
/// @satisfies VICTORIOS-DRV-I210-002-06
inline constexpr uint32_t kRegRdh0 = 0x0C010U;

/// @brief `RX` queue 0 descriptor tail offset (`RDT0`).
/// @satisfies VICTORIOS-DRV-I210-002-07
inline constexpr uint32_t kRegRdt0 = 0x0C018U;

/// @brief `RX` queue 0 control offset (`RXDCTL0`).
/// @satisfies VICTORIOS-DRV-I210-002-07
inline constexpr uint32_t kRegRxdctl0 = 0x0C028U;

/// @brief `TX` queue 0 descriptor base low offset (`TDBAL0`).
/// @satisfies VICTORIOS-DRV-I210-002-07
inline constexpr uint32_t kRegTdbal0 = 0x0E000U;

/// @brief `TX` queue 0 descriptor base high offset (`TDBAH0`).
/// @satisfies VICTORIOS-DRV-I210-002-07
inline constexpr uint32_t kRegTdbah0 = 0x0E004U;

/// @brief `TX` queue 0 descriptor length offset (`TDLEN0`).
/// @satisfies VICTORIOS-DRV-I210-002-07
inline constexpr uint32_t kRegTdlen0 = 0x0E008U;

/// @brief `TX` queue 0 descriptor head offset (`TDH0`).
/// @satisfies VICTORIOS-DRV-I210-002-07
inline constexpr uint32_t kRegTdh0 = 0x0E010U;

/// @brief `TX` queue 0 descriptor tail offset (`TDT0`).
/// @satisfies VICTORIOS-DRV-I210-002-07
inline constexpr uint32_t kRegTdt0 = 0x0E018U;

/// @brief `TX` queue 0 control offset (`TXDCTL0`).
/// @satisfies VICTORIOS-DRV-I210-002-07
inline constexpr uint32_t kRegTxdctl0 = 0x0E028U;

/// @brief Internal non-volatile memory word 0 (`INVM`) offset.
/// @satisfies VICTORIOS-DRV-I210-002-07
inline constexpr uint32_t kRegInvmData0 = 0x12120U;

/// @brief `CTRL` Link Reset bit (`LRST`).
/// @satisfies VICTORIOS-DRV-I210-002-02
inline constexpr uint32_t kCtrlLrst = 1U << 3U;

/// @brief `CTRL` Set Link Up bit (`SLU`).
/// @satisfies VICTORIOS-DRV-I210-002-02
inline constexpr uint32_t kCtrlSlu = 1U << 6U;

/// @brief `CTRL` Software Reset bit (`RST`).
/// @satisfies VICTORIOS-DRV-I210-002-02
inline constexpr uint32_t kCtrlRst = 1U << 26U;

/// @brief `STATUS` Link Up bit (`LU`).
/// @satisfies VICTORIOS-DRV-I210-002-02
inline constexpr uint32_t kStatusLu = 1U << 1U;

/// @brief `RCTL` Receiver Enable bit (`EN`).
/// @satisfies VICTORIOS-DRV-I210-002-02
inline constexpr uint32_t kRctlEn = 1U << 1U;

/// @brief `RCTL` Broadcast Accept Mode bit (`BAM`).
/// @satisfies VICTORIOS-DRV-I210-002-02
inline constexpr uint32_t kRctlBam = 1U << 15U;

/// @brief `RCTL` Strip Ethernet `CRC` bit (`SECRC`).
/// @satisfies VICTORIOS-DRV-I210-002-02
inline constexpr uint32_t kRctlSecrc = 1U << 26U;

/// @brief `TCTL` Transmitter Enable bit (`EN`).
/// @satisfies VICTORIOS-DRV-I210-002-02
inline constexpr uint32_t kTctlEn = 1U << 1U;

/// @brief `TCTL` Pad Short Packets bit (`PSP`).
/// @satisfies VICTORIOS-DRV-I210-002-02
inline constexpr uint32_t kTctlPsp = 1U << 3U;

/// @brief `RXDCTL`/`TXDCTL` queue enable bit (`ENABLE`).
/// @satisfies VICTORIOS-DRV-I210-002-02
inline constexpr uint32_t kQueueEnable = 1U << 25U;

/// @brief `TX` descriptor command flag for End of Packet (`EOP`).
/// @satisfies VICTORIOS-DRV-I210-002-08
inline constexpr uint8_t kTxCmdEop = static_cast<uint8_t>(1U << 0U);

/// @brief `TX` descriptor command flag inserting Ethernet `CRC` (`IFCS`).
/// @satisfies VICTORIOS-DRV-I210-002-08
inline constexpr uint8_t kTxCmdIfcs = static_cast<uint8_t>(1U << 1U);

/// @brief `TX` descriptor command flag requesting status write-back (`RS`).
/// @satisfies VICTORIOS-DRV-I210-002-08
inline constexpr uint8_t kTxCmdRs = static_cast<uint8_t>(1U << 3U);

/// @brief Descriptor status bit reporting hardware completion (`DD`).
/// @satisfies VICTORIOS-DRV-I210-002-08
inline constexpr uint8_t kDescStatDd = static_cast<uint8_t>(1U << 0U);

/// @brief Descriptor status bit reporting end of received frame (`EOP`).
/// @satisfies VICTORIOS-DRV-I210-002-08
inline constexpr uint8_t kDescStatEop = static_cast<uint8_t>(1U << 1U);

/// @brief Descriptor count in each `I210` `RX` and `TX` ring.
/// @satisfies VICTORIOS-DRV-I210-002-08
inline constexpr uint16_t kRingDescCount = 16U;

/// @brief Size in bytes of each preallocated `DMA` packet buffer (`2 kB`).
/// @satisfies VICTORIOS-DRV-I210-002-08
inline constexpr size_t kPacketBufBytes = 2048U;

/// @brief Minimum valid Ethernet frame length in bytes (`14 B`).
/// @satisfies VICTORIOS-DRV-I210-002-08
inline constexpr size_t kMinFrameBytes = 14U;

/// @brief Maximum valid Ethernet frame length in bytes (`1518 B`).
/// @satisfies VICTORIOS-DRV-I210-002-09
inline constexpr size_t kMaxFrameBytes = 1518U;

/// @brief Total `DMA` bytes required for `RX`/`TX` rings and packet buffers (`68 kB`).
/// @satisfies VICTORIOS-DRV-I210-002-09
inline constexpr size_t kTotalDmaBytes = 69632U;

/// @brief Byte offset of the `TX` descriptor ring inside the `DMA` pool.
/// @satisfies VICTORIOS-DRV-I210-002-09
inline constexpr size_t kTxRingOffset = 0x0400U;

/// @brief Byte offset of the `RX` packet buffers inside the `DMA` pool (`4 kB`).
/// @satisfies VICTORIOS-DRV-I210-002-09
inline constexpr size_t kRxBufOffset = 0x1000U;

/// @brief Byte offset of the `TX` packet buffers inside the `DMA` pool (`36 kB`).
/// @satisfies VICTORIOS-DRV-I210-002-09
inline constexpr size_t kTxBufOffset = 0x9000U;

/// @brief Default bounded poll iterations for reset and queue enable transitions.
/// @satisfies VICTORIOS-DRV-I210-002-09
inline constexpr uint32_t kDefaultPollLimit = 64U;

/// @brief `CTRL_EXT` mask asserting driver load and physical function reset completion.
/// @satisfies VICTORIOS-DRV-I210-002-09
inline constexpr uint32_t kCtrlExtDriverInit = (1U << 28U) | (1U << 14U);

/// @brief `MDIC` completion bit signalling the transceiver command finished.
/// @satisfies VICTORIOS-DRV-I210-002-09
inline constexpr uint32_t kMdicReady = 1U << 28U;

/// @brief `MDIC` write command restarting transceiver auto-negotiation on `MII_BMCR`.
/// @satisfies VICTORIOS-DRV-I210-002-09
inline constexpr uint32_t kMdicPhyAutonegRestart = (1U << 26U) | (1U << 21U) | 0x1340U;

/// @brief Receive queue 0 split-receive control register (`SRRCTL0`) offset.
/// @satisfies VICTORIOS-DRV-I210-002-09
inline constexpr uint32_t kRegSrrctl0 = 0x0C00CU;

/// @brief `SRRCTL0` mask selecting advanced one-buffer descriptors with `2 kB` packets.
/// @satisfies VICTORIOS-DRV-I210-002-08
inline constexpr uint32_t kSrrctlAdvOneBuf2K = (1U << 25U) | 2U;

/// @brief Error bitmask in the advanced receive descriptor `statusError` field.
/// @satisfies VICTORIOS-DRV-I210-002-08
inline constexpr uint32_t kRxAdvErrMask = 0xFFF00000U;

/// @brief Packed 16-byte `I210` advanced one-buffer receive descriptor entry.
/// @satisfies VICTORIOS-DRV-I210-002-03
struct [[gnu::packed]] I210RxDesc {
    /// @brief Physical receive buffer address (read) or `RSS` metadata (write-back).
    uint64_t pktAddr { 0ULL };
    /// @brief Extended status (`[19:0]`) and error (`[31:20]`) flags.
    uint32_t statusError { 0U };
    /// @brief Received frame byte count written by hardware.
    uint16_t length { 0U };
    /// @brief `VLAN` tag information written by hardware.
    uint16_t vlan { 0U };
};

static_assert(sizeof(I210RxDesc) == 16U, "I210RxDesc must be 16 bytes");

/// @brief Packed 16-byte `I210` transmit descriptor entry.
/// @satisfies VICTORIOS-DRV-I210-002-03
struct [[gnu::packed]] I210TxDesc {
    /// @brief Physical base address of the transmit buffer.
    uint64_t bufferAddr { 0ULL };
    /// @brief Frame length in bytes.
    uint16_t length { 0U };
    /// @brief Checksum offset byte.
    uint8_t cso { 0U };
    /// @brief Command flags (`EOP`, `IFCS`, `RS`).
    uint8_t cmd { 0U };
    /// @brief Status flags written back by hardware (`DD`).
    uint8_t status { 0U };
    /// @brief Checksum start field.
    uint8_t css { 0U };
    /// @brief VLAN tag field.
    uint16_t special { 0U };
};

static_assert(sizeof(I210TxDesc) == 16U, "I210TxDesc must be 16 bytes");

/// @brief Typed outcome codes returned by `I210Driver` operations.
/// @satisfies VICTORIOS-DRV-I210-002-04
enum class I210Status : uint8_t {
    /// @brief Operation completed without error.
    Ok = 0U,
    /// @brief Caller passed an invalid argument, buffer, or frame length.
    InvalidArgument = 1U,
    /// @brief Controller has not completed initialisation.
    NotInitialized = 2U,
    /// @brief `DMA` pool failed alignment or overflow checks.
    DmaLayoutError = 3U,
    /// @brief Hardware reset or queue enable timed out.
    Timeout = 4U,
    /// @brief Extracted media access address is invalid.
    InvalidMac = 5U,
    /// @brief No completed receive descriptor or free transmit slot is available.
    WouldBlock = 6U,
    /// @brief Hardware reported a descriptor error and zeroed the slot.
    HardwareError = 7U,
};

/// @brief Fixed-size metadata record for a discovered Intel `I210` controller.
/// @satisfies VICTORIOS-DRV-I210-001-03
struct I210DeviceInfo {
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
    /// @brief Decoded physical `BAR0` `MMIO` base address.
    uint64_t bar0Phys { 0ULL };
    /// @brief Decoded physical `BAR3` `MSIX` table base address.
    uint64_t bar3Phys { 0ULL };
};

/// @brief Check whether a `PCI` vendor/device pair matches supported Intel `I210`/`I211`/`82576` hardware.
/// @param vendorId 16-bit `PCI` vendor identifier.
/// @param deviceId 16-bit `PCI` device identifier.
/// @return True when the pair is supported.
/// @satisfies VICTORIOS-DRV-I210-001-04
bool isSupportedI210Id(uint16_t vendorId, uint16_t deviceId) noexcept;

/// @brief Validate and decode a 32-bit `MMIO` `BAR` register value with minimum alignment `minAlign`.
/// @param rawBar Raw 32-bit `BAR` contents.
/// @param minAlign Power-of-two minimum aperture alignment in bytes.
/// @return Aligned physical base address, or zero for I/O or unprogrammed `BAR` values.
/// @satisfies VICTORIOS-DRV-I210-001-04
uint32_t decodeMmioBar(uint32_t rawBar, uint32_t minAlign) noexcept;

/// @brief Validate and decode a 32-bit or 64-bit `MMIO` `BAR` register pair.
/// @param barLow Raw lower 32-bit `BAR` contents.
/// @param barHigh Raw upper 32-bit `BAR` contents (used when type indicates 64-bit).
/// @param minAlign Required power-of-two byte alignment.
/// @return Valid physical base address, or zero when invalid or I/O-space.
/// @satisfies VICTORIOS-DRV-I210-001-04
uint64_t decodeMmioBar64(uint32_t barLow, uint32_t barHigh, uint32_t minAlign) noexcept;

/// @brief Validate a 6-byte unicast Ethernet address (non-zero, non-broadcast).
/// @param mac Six-byte hardware address buffer.
/// @return True when `mac` is a valid unicast address.
/// @satisfies VICTORIOS-DRV-I210-002-05
bool isValidMacAddress(const uint8_t mac[6]) noexcept;

/// @brief Validate `I210` `DMA` ring pool alignment (`128 B`) and non-overflowing bounds.
/// @param dmaPhys Physical base address of the contiguous `DMA` pool.
/// @param byteCount Byte length of the pool.
/// @return True when `dmaPhys` can hold both rings and packet buffers safely.
/// @satisfies VICTORIOS-DRV-I210-002-05
bool isValidDmaRingLayout(uint64_t dmaPhys, size_t byteCount) noexcept;

/// @brief Check whether an Ethernet frame length lies within `[14..1518]` bytes.
/// @param len Frame length in bytes.
/// @return True when `len` is valid.
/// @satisfies VICTORIOS-DRV-I210-002-05
bool isValidFrameLength(size_t len) noexcept;

} // namespace net::intel::i210
