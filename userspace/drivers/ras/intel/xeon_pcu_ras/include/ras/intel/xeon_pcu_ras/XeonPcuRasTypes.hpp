#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding Intel Xeon E5 v4 `PCU` thermal, power, and reset-cause interfaces.
namespace ras::intel::xeon_pcu_ras {

/// @brief Intel `PCI` vendor identifier.
/// @satisfies VICTORIOS-DRV-XEONPCURAS-001-01
inline constexpr uint16_t kIntelVendorId = 0x8086U;

/// @brief `PCU` function 0 device identifier (`ff:1e.0`).
/// @satisfies VICTORIOS-DRV-XEONPCURAS-001-01
inline constexpr uint16_t kPcu0DeviceId = 0x6F98U;

/// @brief `PCU` function 1 device identifier (`ff:1e.1`).
/// @satisfies VICTORIOS-DRV-XEONPCURAS-001-01
inline constexpr uint16_t kPcu1DeviceId = 0x6F99U;

/// @brief `PCU` function 2 device identifier (`ff:1e.2`).
/// @satisfies VICTORIOS-DRV-XEONPCURAS-001-01
inline constexpr uint16_t kPcu2DeviceId = 0x6F9AU;

/// @brief `PCU` function 3 device identifier (`ff:1e.3`).
/// @satisfies VICTORIOS-DRV-XEONPCURAS-001-01
inline constexpr uint16_t kPcu3DeviceId = 0x6FC0U;

/// @brief `PCU` function 4 device identifier (`ff:1e.4`).
/// @satisfies VICTORIOS-DRV-XEONPCURAS-001-01
inline constexpr uint16_t kPcu4DeviceId = 0x6F9CU;

/// @brief `PCU` `ff:1f.0` device identifier.
/// @satisfies VICTORIOS-DRV-XEONPCURAS-001-01
inline constexpr uint16_t kPcu5DeviceId = 0x6F88U;

/// @brief `PCU` `ff:1f.2` device identifier.
/// @satisfies VICTORIOS-DRV-XEONPCURAS-001-01
inline constexpr uint16_t kPcu6DeviceId = 0x6F8AU;

/// @brief Uncore bus number hosting Broadwell-EP `PCU` functions.
/// @satisfies VICTORIOS-DRV-XEONPCURAS-001-01
inline constexpr uint8_t kPcuUncoreBus = 0xFFU;

/// @brief `MCA_ERR_SRC_LOG` error-source register offset inside `ff:1e.2`.
/// @satisfies VICTORIOS-DRV-XEONPCURAS-001-02
inline constexpr uint16_t kRegMcaErrSrcLog = 0x00ECU;

/// @brief Package thermal status register offset inside `ff:1e.0`.
/// @satisfies VICTORIOS-DRV-XEONPCURAS-001-02
inline constexpr uint16_t kRegPkgThermStatus = 0x00B8U;

/// @brief Package power-limit status register offset inside `ff:1e.0`.
/// @satisfies VICTORIOS-DRV-XEONPCURAS-001-02
inline constexpr uint16_t kRegPkgPowerStatus = 0x00BCU;

/// @brief Typed outcome codes returned by `XeonPcuRasDriver`.
/// @satisfies VICTORIOS-DRV-XEONPCURAS-001-03
enum class PcuRasStatus : uint8_t {
    /// @brief Operation completed without error.
    Ok = 0U,
    /// @brief Caller supplied an invalid segment or coordinate.
    InvalidArgument = 1U,
    /// @brief Driver has not completed initialisation.
    NotReady = 2U,
    /// @brief `ECAM` configuration access failed.
    AccessError = 3U,
};

/// @brief Decoded `CATERR`/`IERR`/`MCERR` error-source attribution.
/// @satisfies VICTORIOS-DRV-XEONPCURAS-001-03
struct PcuResetCause {
    /// @brief True when external `CATERR` was asserted.
    bool caterr { false };
    /// @brief True when internal `IERR` was asserted.
    bool internalIerr { false };
    /// @brief True when external `IERR` was asserted.
    bool externalIerr { false };
    /// @brief True when internal `MCERR` was asserted.
    bool internalMcerr { false };
    /// @brief True when external `MCERR` was asserted.
    bool externalMcerr { false };
    /// @brief True when any fatal error-source bit was latched.
    bool anyLatched { false };
};

/// @brief Decoded package thermal and power-limit fault indicators.
/// @satisfies VICTORIOS-DRV-XEONPCURAS-001-03
struct PcuThermalPowerFault {
    /// @brief True when `THERMTRIP` thermal shutdown occurred.
    bool thermTrip { false };
    /// @brief True when `PROCHOT` was asserted.
    bool procHot { false };
    /// @brief True when `VR` hot alarm was asserted.
    bool vrHot { false };
    /// @brief True when package over-temperature alarm was asserted.
    bool packageOverTemp { false };
    /// @brief True when power-limit clipping was active.
    bool powerLimitClipped { false };
};

/// @brief Combined `PCU` fault report produced by `XeonPcuRasDriver`.
/// @satisfies VICTORIOS-DRV-XEONPCURAS-001-03
struct PcuFaultReport {
    /// @brief Decoded `MCA_ERR_SRC_LOG` reset/error-source flags.
    PcuResetCause resetCause {};
    /// @brief Decoded thermal and power-limit status flags.
    PcuThermalPowerFault thermalPower {};
    /// @brief Raw `MCA_ERR_SRC_LOG` dword captured for `R/W1C` clear.
    uint32_t rawErrSrcLog { 0U };
};

/// @brief Discovered `PCU` function metadata record.
/// @satisfies VICTORIOS-DRV-XEONPCURAS-001-03
struct XeonPcuDeviceInfo {
    /// @brief `PCI` bus number (`0xFF`).
    uint8_t bus { 0U };
    /// @brief `PCI` device slot (`0x1E` or `0x1F`).
    uint8_t device { 0U };
    /// @brief `PCI` function index `[0..7]`.
    uint8_t function { 0U };
    /// @brief Matched `PCI` device identifier.
    uint16_t deviceId { 0U };
};

/// @brief Check whether a `PCI` vendor/device pair matches supported Broadwell-EP `PCU` functions.
/// @param vendorId 16-bit `PCI` vendor identifier.
/// @param deviceId 16-bit `PCI` device identifier.
/// @return True for `ff:1e.0..4` and `ff:1f.0`/`1f.2`.
/// @satisfies VICTORIOS-DRV-XEONPCURAS-001-04
bool isSupportedPcuId(uint16_t vendorId, uint16_t deviceId) noexcept;

/// @brief Decode `MCA_ERR_SRC_LOG` into `CATERR`, `IERR`, and `MCERR` flags.
/// @param regVal Raw 32-bit `MCA_ERR_SRC_LOG` dword.
/// @param outCause Receives decoded error-source attribution flags.
/// @satisfies VICTORIOS-DRV-XEONPCURAS-001-04
void decodeMcaErrSrcLog(uint32_t regVal, PcuResetCause& outCause) noexcept;

/// @brief Decode package thermal and power status registers into fault flags.
/// @param thermReg Raw 32-bit package thermal status register dword.
/// @param pwrReg Raw 32-bit package power status register dword.
/// @param outFault Receives decoded thermal and power-limit fault flags.
/// @satisfies VICTORIOS-DRV-XEONPCURAS-001-04
void decodeThermPowerStatus(uint32_t thermReg, uint32_t pwrReg, PcuThermalPowerFault& outFault) noexcept;

} // namespace ras::intel::xeon_pcu_ras
