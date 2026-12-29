#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding Intel Xeon E5 v4 `IMC` `EDAC` and thermal monitor interfaces.
namespace ras::intel::xeon_imc_edac {

/// @brief Intel `PCI` vendor identifier.
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-001-01
inline constexpr uint16_t kIntelVendorId = 0x8086U;

/// @brief `MC0` Target Address/Thermal/`RAS` device identifier (`ff:13.0`).
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-001-01
inline constexpr uint16_t kMc0TaDeviceId = 0x6FA8U;

/// @brief `MC1` Target Address/Thermal/`RAS` device identifier (`ff:16.0`).
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-001-01
inline constexpr uint16_t kMc1TaDeviceId = 0x6F68U;

/// @brief `MC0` Channel 0 Error device identifier (`ff:14.2`).
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-001-01
inline constexpr uint16_t kMc0Ch0ErrDeviceId = 0x6FB2U;

/// @brief `MC0` Channel 1 Error device identifier (`ff:14.3`).
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-001-01
inline constexpr uint16_t kMc0Ch1ErrDeviceId = 0x6FB3U;

/// @brief `MC1` Channel 0 Error device identifier (`ff:17.2`).
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-001-01
inline constexpr uint16_t kMc1Ch0ErrDeviceId = 0x6FD2U;

/// @brief `MC1` Channel 1 Error device identifier (`ff:17.3`).
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-001-01
inline constexpr uint16_t kMc1Ch1ErrDeviceId = 0x6FD3U;

/// @brief Uncore bus number hosting Broadwell-EP `IMC` functions.
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-001-01
inline constexpr uint8_t kImcUncoreBus = 0xFFU;

/// @brief `CORRERRCNT` rank-pair corrected error counter base offset.
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-001-02
inline constexpr uint16_t kRegCorrErrCnt0 = 0x0104U;

/// @brief `CORRERRCNT` clear word (`RW1C` overflow bits `15`/`31`, zeroed counts).
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-001-02
inline constexpr uint32_t kCorrErrCntClearMask = 0x80008000U;

/// @brief `CORRERRTHRSHLD` corrected error threshold base offset.
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-001-02
inline constexpr uint16_t kRegCorrErrThrshld0 = 0x0118U;

/// @brief Channel `DIMM` temperature status register offset.
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-001-02
inline constexpr uint16_t kRegDimmTempStat = 0x0150U;

/// @brief `TAD` wayness rule register offset.
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-001-02
inline constexpr uint16_t kRegTadWayness0 = 0x0080U;

/// @brief Maximum memory controllers supported per socket.
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-001-02
inline constexpr uint8_t kMaxMemoryControllers = 2U;

/// @brief Maximum `DRAM` channels per socket (`MC0` ch `0..1`, `MC1` ch `0..1`).
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-001-02
inline constexpr uint8_t kMaxImcChannels = 4U;

/// @brief Typed outcome codes returned by `XeonImcEdacDriver`.
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-001-03
enum class ImcEdacStatus : uint8_t {
    /// @brief Operation completed without error.
    Ok = 0U,
    /// @brief Caller supplied an invalid channel or parameter.
    InvalidArgument = 1U,
    /// @brief Driver has not completed initialisation.
    NotReady = 2U,
    /// @brief `ECAM` configuration access failed.
    AccessError = 3U,
};

/// @brief Discovered `IMC` channel error function coordinate.
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-001-03
struct ImcChannelInfo {
    /// @brief Memory controller index (`0` or `1`).
    uint8_t mc { 0U };
    /// @brief Local channel index on `mc` (`0` or `1`).
    uint8_t channel { 0U };
    /// @brief `PCI` bus number (`0xFF`).
    uint8_t bus { 0U };
    /// @brief `PCI` device slot (`0x14` or `0x17`).
    uint8_t device { 0U };
    /// @brief `PCI` function index (`2` or `3`).
    uint8_t function { 0U };
    /// @brief Matched `PCI` device identifier.
    uint16_t deviceId { 0U };
};

/// @brief Decoded `ECC` and thermal fault report for one `DRAM` channel.
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-001-03
struct ImcFaultReport {
    /// @brief Memory controller index (`0` or `1`).
    uint8_t mc { 0U };
    /// @brief Local channel index (`0` or `1`).
    uint8_t channel { 0U };
    /// @brief Even-rank corrected `ECC` error count.
    uint16_t evenCorrErrors { 0U };
    /// @brief Odd-rank corrected `ECC` error count.
    uint16_t oddCorrErrors { 0U };
    /// @brief True when either counter latched overflow.
    bool overflow { false };
    /// @brief Reported `DIMM` temperature in degrees Celsius.
    uint8_t tempCelsius { 0U };
    /// @brief True when `DIMM` temperature exceeded the alarm threshold.
    bool overTemp { false };
    /// @brief True when memory thermal throttling is asserted.
    bool throttled { false };
};

/// @brief Check whether a `PCI` vendor/device pair matches supported `IMC` error functions.
/// @param vendorId 16-bit `PCI` vendor identifier.
/// @param deviceId 16-bit `PCI` device identifier.
/// @return True for Broadwell-EP `MC0`/`MC1` error and target-address functions.
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-001-04
bool isSupportedImcId(uint16_t vendorId, uint16_t deviceId) noexcept;

/// @brief Decode one `TAD` wayness rule to map a physical address to a channel index.
/// @param tadWayness Raw `TADWAYNESS` register dword.
/// @param physAddr Physical byte address to decode.
/// @param outChannel Receives channel index `[0..3]`.
/// @return True when interleave way is valid (`1`, `2`, `3`, or `4`).
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-001-04
bool decodeTadChannel(uint32_t tadWayness, uint64_t physAddr, uint8_t& outChannel) noexcept;

/// @brief Decode a `CORRERRCNT` register into even/odd rank error counts and overflow flag.
/// @param regVal Raw 32-bit `CORRERRCNT` dword.
/// @param outEven Receives 15-bit even-rank corrected error count.
/// @param outOdd Receives 15-bit odd-rank corrected error count.
/// @param outOverflow Receives true when bit 15 or bit 31 overflow flag is set.
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-001-04
void decodeCorrErrCnt(uint32_t regVal, uint16_t& outEven, uint16_t& outOdd, bool& outOverflow) noexcept;

/// @brief Decode `DIMMTEMPSTAT` register into temperature, over-temp, and throttle flags.
/// @param regVal Raw 32-bit `DIMMTEMPSTAT` dword.
/// @param outTempC Receives temperature in degrees Celsius (`bits [7:0]`).
/// @param outOverTemp Receives true when bit 16 over-temp alarm is asserted.
/// @param outThrottled Receives true when bit 17 throttle indicator is asserted.
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-001-04
void decodeDimmTempStatus(uint32_t regVal, uint8_t& outTempC, bool& outOverTemp, bool& outThrottled) noexcept;

} // namespace ras::intel::xeon_imc_edac
