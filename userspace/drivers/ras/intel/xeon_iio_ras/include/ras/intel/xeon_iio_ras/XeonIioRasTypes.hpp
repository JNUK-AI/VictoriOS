#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding Intel Xeon E5 v4 `IIO` `RAS` fault-attribution driver interfaces.
namespace ras::intel::xeon_iio_ras {

/// @brief Intel `PCI` vendor identifier.
/// @satisfies VICTORIOS-DRV-XEONIIORAS-001-01
inline constexpr uint16_t kIntelVendorId = 0x8086U;

/// @brief Xeon E5 v4 `IIO` `RAS` device identifier (`00:05.2`, `rev 01`).
/// @satisfies VICTORIOS-DRV-XEONIIORAS-001-01
inline constexpr uint16_t kXeonIioRasDeviceId = 0x6F2AU;

/// @brief `PCI` base class and subclass triplet for System Peripheral (`0x088000`).
/// @satisfies VICTORIOS-DRV-XEONIIORAS-001-01
inline constexpr uint32_t kPciClassSystemPeripheral = 0x00088000U;

/// @brief `PCI` configuration offset for Vendor and Device identifiers.
/// @satisfies VICTORIOS-DRV-XEONIIORAS-001-01
inline constexpr uint8_t kPciRegVendorDevice = 0x00U;

/// @brief `PCI` configuration offset for Revision and Class Code.
/// @satisfies VICTORIOS-DRV-XEONIIORAS-001-01
inline constexpr uint8_t kPciRegClassRev = 0x08U;

/// @brief `VT-d` uncorrectable error status register offset inside `00:05.2`.
/// @satisfies VICTORIOS-DRV-XEONIIORAS-001-02
inline constexpr uint16_t kRegVtUncErrSts = 0x01A8U;

/// @brief Global system error status register (`GSYSST`) offset inside `00:05.2`.
/// @satisfies VICTORIOS-DRV-XEONIIORAS-001-02
inline constexpr uint16_t kRegGsysst = 0x01B0U;

/// @brief Global fatal error status register (`GFERRST`) offset inside `00:05.2`.
/// @satisfies VICTORIOS-DRV-XEONIIORAS-001-02
inline constexpr uint16_t kRegGferrst = 0x01C4U;

/// @brief Global non-fatal error status register (`GNERRST`) offset inside `00:05.2`.
/// @satisfies VICTORIOS-DRV-XEONIIORAS-001-02
inline constexpr uint16_t kRegGnerrst = 0x01C8U;

/// @brief `IIO` core error status register offset inside `00:05.2`.
/// @satisfies VICTORIOS-DRV-XEONIIORAS-001-02
inline constexpr uint16_t kRegIioErrSt = 0x01D0U;

/// @brief Severity classification reported by `IIO` `RAS` attribution.
/// @satisfies VICTORIOS-DRV-XEONIIORAS-001-03
enum class IioFaultSeverity : uint8_t {
    /// @brief No latched hardware fault present.
    None = 0U,
    /// @brief Correctable physical-layer or link error.
    Correctable = 1U,
    /// @brief Non-fatal recoverable fabric or protocol error.
    NonFatal = 2U,
    /// @brief Fatal unrecoverable fabric or `DMA` error.
    Fatal = 3U,
};

/// @brief Decoded root cause category for an `IIO` or `AER` fault.
/// @satisfies VICTORIOS-DRV-XEONIIORAS-001-03
enum class IioRootCause : uint8_t {
    /// @brief No fault detected.
    None = 0U,
    /// @brief `PCI` Express completion timeout.
    CompletionTimeout = 1U,
    /// @brief Poisoned Transaction Layer Packet (`TLP`).
    PoisonedTlp = 2U,
    /// @brief Malformed `TLP` or protocol violation.
    MalformedTlp = 3U,
    /// @brief Surprise link-down or fatal port event.
    LinkDown = 4U,
    /// @brief `IOMMU` `VT-d` remapping fault.
    VtdFault = 5U,
    /// @brief Unclassified `IIO` or root-port error bit.
    Other = 6U,
};

/// @brief Typed outcome codes returned by `XeonIioRasDriver`.
/// @satisfies VICTORIOS-DRV-XEONIIORAS-001-03
enum class IioRasStatus : uint8_t {
    /// @brief Operation completed cleanly.
    Ok = 0U,
    /// @brief Caller supplied an invalid coordinate or offset.
    InvalidArgument = 1U,
    /// @brief Driver has not completed initialisation.
    NotReady = 2U,
    /// @brief Target `ECAM` configuration read failed.
    AccessError = 3U,
};

/// @brief Discovered `00:05.2` `IIO` `RAS` controller metadata.
/// @satisfies VICTORIOS-DRV-XEONIIORAS-001-03
struct XeonIioRasDeviceInfo {
    /// @brief `PCI` bus number.
    uint8_t bus { 0U };
    /// @brief `PCI` device slot `[0..31]`.
    uint8_t device { 0U };
    /// @brief `PCI` function index `[0..7]`.
    uint8_t function { 0U };
    /// @brief `PCI` vendor identifier.
    uint16_t vendorId { 0U };
    /// @brief `PCI` device identifier.
    uint16_t deviceId { 0U };
};

/// @brief Full correlated fault report pinning faulting `BDF`, severity, and root cause.
/// @satisfies VICTORIOS-DRV-XEONIIORAS-001-03
struct IioFaultAttribution {
    /// @brief Faulting `PCI` bus number (from `AER` source ID or `IIO` device).
    uint8_t bus { 0U };
    /// @brief Faulting `PCI` device slot.
    uint8_t device { 0U };
    /// @brief Faulting `PCI` function index.
    uint8_t function { 0U };
    /// @brief Highest observed error severity.
    IioFaultSeverity severity { IioFaultSeverity::None };
    /// @brief Decoded root cause category.
    IioRootCause rootCause { IioRootCause::None };
    /// @brief Captured `GFERRST` dword.
    uint32_t gferrst { 0U };
    /// @brief Captured `GNERRST` dword.
    uint32_t gnerrst { 0U };
    /// @brief Captured `VT-d` uncorrectable status dword.
    uint32_t vtdUncErr { 0U };
    /// @brief Captured `AER` uncorrectable status dword.
    uint32_t aerUncorr { 0U };
    /// @brief Captured `AER` correctable status dword.
    uint32_t aerCorr { 0U };
    /// @brief Captured Root Port `AER` Root Error Status dword (`+0x30`).
    uint32_t rootErrStatus { 0U };
};

/// @brief Check whether a `PCI` vendor/device pair matches Xeon E5 v4 `IIO` `RAS`.
/// @param vendorId 16-bit `PCI` vendor identifier.
/// @param deviceId 16-bit `PCI` device identifier.
/// @return True for `8086:6f2a`.
/// @satisfies VICTORIOS-DRV-XEONIIORAS-001-04
bool isSupportedIioRasId(uint16_t vendorId, uint16_t deviceId) noexcept;

/// @brief Classify `IIO` global and `AER` status bits into severity and root cause.
/// @param gferrst Captured `GFERRST` dword.
/// @param gnerrst Captured `GNERRST` dword.
/// @param vtdUncErr Captured `VT-d` uncorrectable error status dword.
/// @param aerUncorr Captured `AER` uncorrectable status dword.
/// @param aerCorr Captured `AER` correctable status dword.
/// @return Classified root-cause enum value.
/// @satisfies VICTORIOS-DRV-XEONIIORAS-001-04
IioRootCause classifyIioRootCause(
    uint32_t gferrst, uint32_t gnerrst, uint32_t vtdUncErr, uint32_t aerUncorr, uint32_t aerCorr) noexcept;

/// @brief Compute highest severity from `IIO`, `VT-d`, and `AER` status registers.
/// @param gferrst Captured `GFERRST` dword.
/// @param gnerrst Captured `GNERRST` dword.
/// @param vtdUncErr Captured `VT-d` uncorrectable error status dword.
/// @param aerUncorr Captured `AER` uncorrectable status dword.
/// @param aerCorr Captured `AER` correctable status dword.
/// @return Highest active `IioFaultSeverity`.
/// @satisfies VICTORIOS-DRV-XEONIIORAS-001-04
IioFaultSeverity classifyIioSeverity(
    uint32_t gferrst, uint32_t gnerrst, uint32_t vtdUncErr, uint32_t aerUncorr, uint32_t aerCorr) noexcept;

} // namespace ras::intel::xeon_iio_ras
