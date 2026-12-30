#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding generic Intel and `AMD` `HDA` controller driver interfaces.
namespace audio::generic::hda {

/// @brief `PCI` class code triplet identifying a High Definition Audio controller.
/// @satisfies VICTORIOS-DRV-HDA-001-01
inline constexpr uint32_t kPciClassHda = 0x00040300U;

/// @brief Alternate `PCI` class code triplet identifying an `HDA` controller (`progIf 0x80`).
/// @satisfies VICTORIOS-DRV-HDA-001-01
inline constexpr uint32_t kPciClassHdaAlt = 0x00040380U;

/// @brief Standard `HDA` `BAR0` aperture size in bytes (`16 kB`).
/// @satisfies VICTORIOS-DRV-HDA-001-01
inline constexpr uint32_t kHdaBar0Bytes = 0x4000U;

/// @brief `PCI` configuration offset for Vendor and Device identifiers.
/// @satisfies VICTORIOS-DRV-HDA-001-02
inline constexpr uint8_t kPciRegVendorDevice = 0x00U;

/// @brief `PCI` configuration offset for Command and Status words.
/// @satisfies VICTORIOS-DRV-HDA-001-02
inline constexpr uint8_t kPciRegCommandStatus = 0x04U;

/// @brief `PCI` configuration offset for Revision and Class Code.
/// @satisfies VICTORIOS-DRV-HDA-001-02
inline constexpr uint8_t kPciRegClassRev = 0x08U;

/// @brief `PCI` configuration offset for `BAR0` low dword.
/// @satisfies VICTORIOS-DRV-HDA-001-02
inline constexpr uint8_t kPciRegBar0Low = 0x10U;

/// @brief `PCI` configuration offset for `BAR0` high dword.
/// @satisfies VICTORIOS-DRV-HDA-001-02
inline constexpr uint8_t kPciRegBar0High = 0x14U;

/// @brief `PCI` configuration offset for Interrupt Line and Pin.
/// @satisfies VICTORIOS-DRV-HDA-001-02
inline constexpr uint8_t kPciRegInterrupt = 0x3CU;

/// @brief `PCI` command mask enabling `MMIO` decoding and bus-master `DMA`.
/// @satisfies VICTORIOS-DRV-HDA-001-02
inline constexpr uint32_t kPciCmdMemAndBusMaster = 0x00000006U;

/// @brief Global Capabilities register (`GCAP`) offset.
/// @satisfies VICTORIOS-DRV-HDA-002-01
inline constexpr uint32_t kRegGcap = 0x00U;

/// @brief Global Control register (`GCTL`) offset.
/// @satisfies VICTORIOS-DRV-HDA-002-01
inline constexpr uint32_t kRegGctl = 0x08U;

/// @brief State Change Status register (`STATESTS`) offset.
/// @satisfies VICTORIOS-DRV-HDA-002-01
inline constexpr uint32_t kRegStateSts = 0x0EU;

/// @brief Interrupt Control register (`INTCTL`) offset.
/// @satisfies VICTORIOS-DRV-HDA-002-01
inline constexpr uint32_t kRegIntCtl = 0x20U;

/// @brief Interrupt Status register (`INTSTS`) offset.
/// @satisfies VICTORIOS-DRV-HDA-002-01
inline constexpr uint32_t kRegIntSts = 0x24U;

/// @brief `CORB` Lower Base Address offset.
/// @satisfies VICTORIOS-DRV-HDA-002-01
inline constexpr uint32_t kRegCorbLbase = 0x40U;

/// @brief `CORB` Upper Base Address offset.
/// @satisfies VICTORIOS-DRV-HDA-002-01
inline constexpr uint32_t kRegCorbUbase = 0x44U;

/// @brief `CORB` Write Pointer offset.
/// @satisfies VICTORIOS-DRV-HDA-002-01
inline constexpr uint32_t kRegCorbWp = 0x48U;

/// @brief `CORB` Read Pointer offset.
/// @satisfies VICTORIOS-DRV-HDA-002-01
inline constexpr uint32_t kRegCorbRp = 0x4AU;

/// @brief `CORB` Control offset.
/// @satisfies VICTORIOS-DRV-HDA-002-01
inline constexpr uint32_t kRegCorbCtl = 0x4CU;

/// @brief `CORB` Size offset.
/// @satisfies VICTORIOS-DRV-HDA-002-06
inline constexpr uint32_t kRegCorbSize = 0x4EU;

/// @brief `RIRB` Lower Base Address offset.
/// @satisfies VICTORIOS-DRV-HDA-002-06
inline constexpr uint32_t kRegRirbLbase = 0x50U;

/// @brief `RIRB` Upper Base Address offset.
/// @satisfies VICTORIOS-DRV-HDA-002-06
inline constexpr uint32_t kRegRirbUbase = 0x54U;

/// @brief `RIRB` Write Pointer offset.
/// @satisfies VICTORIOS-DRV-HDA-002-06
inline constexpr uint32_t kRegRirbWp = 0x58U;

/// @brief `RIRB` Interrupt Count offset.
/// @satisfies VICTORIOS-DRV-HDA-002-06
inline constexpr uint32_t kRegRintCnt = 0x5AU;

/// @brief `RIRB` Control offset.
/// @satisfies VICTORIOS-DRV-HDA-002-06
inline constexpr uint32_t kRegRirbCtl = 0x5CU;

/// @brief `RIRB` Status offset.
/// @satisfies VICTORIOS-DRV-HDA-002-06
inline constexpr uint32_t kRegRirbSts = 0x5DU;

/// @brief `RIRB` Size offset.
/// @satisfies VICTORIOS-DRV-HDA-002-06
inline constexpr uint32_t kRegRirbSize = 0x5EU;

/// @brief Base offset of stream descriptor register bank `0`.
/// @satisfies VICTORIOS-DRV-HDA-002-06
inline constexpr uint32_t kRegStreamBase = 0x80U;

/// @brief Byte stride between consecutive stream descriptor register banks.
/// @satisfies VICTORIOS-DRV-HDA-002-06
inline constexpr uint32_t kStreamStride = 0x20U;

/// @brief `GCAP` 64-bit addressing support bit (`64OK`).
/// @satisfies VICTORIOS-DRV-HDA-002-02
inline constexpr uint32_t kGcap64Ok = 1U << 0U;

/// @brief `GCTL` Controller Reset bit (`CRST`).
/// @satisfies VICTORIOS-DRV-HDA-002-02
inline constexpr uint32_t kGctlCrst = 1U << 0U;

/// @brief `CORBRP` reset bit (`CORBRPRST`).
/// @satisfies VICTORIOS-DRV-HDA-002-02
inline constexpr uint32_t kCorbRpReset = 1U << 15U;

/// @brief `CORBCTL`/`RIRBCTL` `DMA` run bit.
/// @satisfies VICTORIOS-DRV-HDA-002-02
inline constexpr uint32_t kRingCtlRun = 1U << 1U;

/// @brief `RIRBSTS` write-one-to-clear interrupt and overrun mask.
/// @satisfies VICTORIOS-DRV-HDA-002-02
inline constexpr uint8_t kRirbStsClearMask = 0x05U;

/// @brief Stream Control reset bit (`SRST`).
/// @satisfies VICTORIOS-DRV-HDA-002-02
inline constexpr uint32_t kSdCtlReset = 1U << 0U;

/// @brief Stream Control run bit (`RUN`).
/// @satisfies VICTORIOS-DRV-HDA-002-02
inline constexpr uint32_t kSdCtlRun = 1U << 1U;

/// @brief Contiguous `DMA` pool byte size holding `CORB`, `RIRB`, and `BDL` (`8 kB`).
/// @satisfies VICTORIOS-DRV-HDA-002-02
inline constexpr size_t kHdaDmaBytes = 8192U;

/// @brief Default bounded polling limit.
/// @satisfies VICTORIOS-DRV-HDA-002-02
inline constexpr uint32_t kDefaultPollLimit = 64U;

/// @brief `RIRB` Response-Ex codec address mask (`bits [3:0]`).
/// @satisfies VICTORIOS-DRV-HDA-002-07
inline constexpr uint32_t kRirbExCodecMask = 0x0000000FU;

/// @brief `RIRB` Response-Ex unsolicited event flag (`bit 4`).
/// @satisfies VICTORIOS-DRV-HDA-002-07
inline constexpr uint32_t kRirbExUnsol = 1U << 4U;

/// @brief Bounded software queue capacity for unsolicited `RIRB` events.
/// @satisfies VICTORIOS-DRV-HDA-002-07
inline constexpr size_t kUnsolQueueDepth = 8U;

/// @brief Packed 16-byte `HDA` Buffer Descriptor List (`BDL`) entry.
/// @satisfies VICTORIOS-DRV-HDA-002-03
struct [[gnu::packed]] HdaBdlEntry {
    /// @brief Physical base address of the audio buffer (`128 B` aligned).
    uint64_t address { 0ULL };
    /// @brief Buffer length in bytes.
    uint32_t length { 0U };
    /// @brief Interrupt on completion flag (`bit 0`).
    uint32_t ioc { 0U };
};

static_assert(sizeof(HdaBdlEntry) == 16U, "HdaBdlEntry must be 16 bytes");

/// @brief Typed outcome codes returned by `HdaDriver` operations.
/// @satisfies VICTORIOS-DRV-HDA-002-04
enum class HdaStatus : uint8_t {
    /// @brief Operation completed without error.
    Ok = 0U,
    /// @brief Caller supplied an invalid argument, format, or codec address.
    InvalidArgument = 1U,
    /// @brief Controller has not completed initialisation.
    NotInitialized = 2U,
    /// @brief `DMA` pool failed alignment or `64OK` checks.
    DmaLayoutError = 3U,
    /// @brief Bounded polling limit expired waiting for hardware.
    Timeout = 4U,
};

/// @brief Fixed-size metadata record for a discovered `HDA` controller.
/// @satisfies VICTORIOS-DRV-HDA-001-03
struct HdaDeviceInfo {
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

/// @brief Check whether a `PCI` class word matches `HDA` (`0x040300` or `0x040380`).
/// @param classRev Raw 32-bit `PCI` class and revision dword.
/// @return True when the function is an `HDA` controller.
/// @satisfies VICTORIOS-DRV-HDA-001-04
bool isHdaPciClass(uint32_t classRev) noexcept;

/// @brief Decode a 32-bit or 64-bit `MMIO` `BAR0` pair with `16 kB` alignment checks.
/// @param barLow Raw `BAR0` low dword.
/// @param barHigh Raw `BAR0` high dword.
/// @return Valid physical base address, or zero when invalid or I/O-space.
/// @satisfies VICTORIOS-DRV-HDA-001-04
uint64_t decodeHdaBar0(uint32_t barLow, uint32_t barHigh) noexcept;

/// @brief Encode a 32-bit `CORB` codec command verb.
/// @param codecAddr Codec address (`0..14`).
/// @param nodeId Node identifier (`0..127`).
/// @param payload20 Twenty-bit verb and parameter payload.
/// @param outVerb Receives the encoded 32-bit command verb.
/// @return True when `codecAddr` and `nodeId` lie inside bounds.
/// @satisfies VICTORIOS-DRV-HDA-002-05
bool encodeCodecVerb(uint8_t codecAddr, uint8_t nodeId, uint32_t payload20, uint32_t& outVerb) noexcept;

/// @brief Encode a 16-bit `HDA` stream format descriptor for linear pulse-code audio.
/// @param sampleRateHz Sample rate (`48000` or `44100` Hz).
/// @param channels Channel count (`1..8`).
/// @param bitsPerSample Sample width (`16`, `24`, or `32` bits).
/// @param outFormat Receives the encoded stream format word.
/// @return True when all audio parameters are valid.
/// @satisfies VICTORIOS-DRV-HDA-002-05
bool encodePcmFormat(uint32_t sampleRateHz, uint8_t channels, uint8_t bitsPerSample, uint16_t& outFormat) noexcept;

/// @brief Validate `HDA` `DMA` pool alignment (`128 B`), size, and `64OK` bounds.
/// @param dmaPhys Physical base address of the `DMA` pool.
/// @param byteCount Pool length in bytes.
/// @param gcap Controller `GCAP` register value.
/// @return True when the layout is valid and addressable.
/// @satisfies VICTORIOS-DRV-HDA-002-05
bool validateHdaDmaLayout(uint64_t dmaPhys, size_t byteCount, uint32_t gcap) noexcept;

/// @brief Test whether a `64`-bit `RIRB` entry is an unsolicited codec event.
/// @param rirbEntry Raw `64`-bit `RIRB` response entry.
/// @return True when the `Response-Ex` unsolicited flag (`bit 4`) is set.
/// @satisfies VICTORIOS-DRV-HDA-002-07
bool isUnsolicitedRirbEntry(uint64_t rirbEntry) noexcept;

/// @brief Test whether a `RIRB` entry is a solicited response from `expectedCodecAddr`.
/// @param rirbEntry Raw `64`-bit `RIRB` response entry.
/// @param expectedCodecAddr Target codec address (`0..14`).
/// @return True when solicited and codec address matches exactly.
/// @satisfies VICTORIOS-DRV-HDA-002-07
bool isMatchingSolicitedResponse(uint64_t rirbEntry, uint8_t expectedCodecAddr) noexcept;

} // namespace audio::generic::hda
