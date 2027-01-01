#pragma once

#include <stddef.h>
#include <stdint.h>

namespace victorios::arch::x86_64 {

/// @brief `MSR` index for `IA32_MCG_CAP` reporting bank count and capabilities.
/// @satisfies VICTORIOS-ARCH-MCA-001-01
inline constexpr uint32_t kMsrMcgCap = 0x00000179U;

/// @brief `MSR` index for `IA32_MCG_STATUS` reporting global machine-check status.
/// @satisfies VICTORIOS-ARCH-MCA-001-01
inline constexpr uint32_t kMsrMcgStatus = 0x0000017AU;

/// @brief `IA32_MCG_STATUS` restart instruction pointer valid bit (`RIPV`).
/// @satisfies VICTORIOS-ARCH-MCA-001-01
inline constexpr uint64_t kMcgStatusRipv = 1ULL << 0U;

/// @brief `IA32_MCG_STATUS` machine-check in progress bit (`MCIP`).
/// @satisfies VICTORIOS-ARCH-MCA-001-01
inline constexpr uint64_t kMcgStatusMcip = 1ULL << 2U;

/// @brief Base `MSR` index for bank 0 `IA32_MC0_CTL` (`+1` status, `+2` addr, `+3` misc).
/// @satisfies VICTORIOS-ARCH-MCA-001-01
inline constexpr uint32_t kMsrMcBankBase = 0x00000400U;

/// @brief Static upper bound on `MCA` banks scanned during `#MC` handling.
/// @satisfies VICTORIOS-ARCH-MCA-001-01
inline constexpr uint8_t kMcaMaxBanks = 32U;

/// @brief `IA32_MCi_STATUS` valid bit (`VAL`, bit 63).
/// @satisfies VICTORIOS-ARCH-MCA-001-01
inline constexpr uint64_t kMciStatusVal = 1ULL << 63U;

/// @brief `IA32_MCi_STATUS` overflow bit (`OVER`, bit 62).
/// @satisfies VICTORIOS-ARCH-MCA-001-01
inline constexpr uint64_t kMciStatusOver = 1ULL << 62U;

/// @brief `IA32_MCi_STATUS` uncorrected error bit (`UC`, bit 61).
/// @satisfies VICTORIOS-ARCH-MCA-001-01
inline constexpr uint64_t kMciStatusUc = 1ULL << 61U;

/// @brief `IA32_MCi_STATUS` miscellaneous register valid bit (`MISCV`, bit 59).
/// @satisfies VICTORIOS-ARCH-MCA-001-01
inline constexpr uint64_t kMciStatusMiscv = 1ULL << 59U;

/// @brief `IA32_MCi_STATUS` address register valid bit (`ADDRV`, bit 58).
/// @satisfies VICTORIOS-ARCH-MCA-001-03
inline constexpr uint64_t kMciStatusAddrv = 1ULL << 58U;

/// @brief `IA32_MCi_STATUS` processor context corrupt bit (`PCC`, bit 57).
/// @satisfies VICTORIOS-ARCH-MCA-001-03
inline constexpr uint64_t kMciStatusPcc = 1ULL << 57U;

/// @brief High-level hardware fault domain decoded from an `MCA` error code.
/// @satisfies VICTORIOS-ARCH-MCA-001-02
enum class McaFaultCategory : uint8_t {
    /// @brief No valid error recorded in the bank.
    None = 0U,
    /// @brief Memory controller or `DRAM` error (`0x0080..0x00FF`).
    MemoryController = 1U,
    /// @brief Cache hierarchy error (`0x0100..0x01FF`).
    CacheHierarchy = 2U,
    /// @brief Bus, interconnect, or `IIO` error (`0x0800..0x0FFF`).
    BusInterconnect = 3U,
    /// @brief Internal timer watchdog error (`0x0400`).
    InternalTimer = 4U,
    /// @brief Internal thermal or power error (`0x0402` or `0x0406`).
    ThermalOrPower = 5U,
    /// @brief Valid error outside the recognised compound groups.
    Unclassified = 6U,
};

/// @brief Decoded fault record extracted from one `IA32_MCi` register bank.
/// @satisfies VICTORIOS-ARCH-MCA-001-02
struct McaDecodedFault {
    /// @brief Zero-based `MCA` bank index.
    uint8_t bank { 0U };
    /// @brief Classified hardware fault domain.
    McaFaultCategory category { McaFaultCategory::None };
    /// @brief Architectural 16-bit compound `MCA` error code.
    uint16_t mcaCode { 0U };
    /// @brief Model-specific 16-bit error code (`bits [31:16]`).
    uint16_t modelCode { 0U };
    /// @brief Faulting physical address when `addressValid` is true.
    uint64_t address { 0ULL };
    /// @brief Miscellaneous syndrome register when `miscValid` is true.
    uint64_t misc { 0ULL };
    /// @brief True when `IA32_MCi_STATUS.VAL` is set.
    bool valid { false };
    /// @brief True when `IA32_MCi_STATUS.UC` is set.
    bool uncorrected { false };
    /// @brief True when `IA32_MCi_STATUS.OVER` is set.
    bool overflow { false };
    /// @brief True when `IA32_MCi_STATUS.PCC` is set.
    bool processorContextCorrupt { false };
    /// @brief True when `IA32_MCi_STATUS.ADDRV` is set.
    bool addressValid { false };
    /// @brief True when `IA32_MCi_STATUS.MISCV` is set.
    bool miscValid { false };
};

/// @brief Aggregate result produced by scanning all implemented `MCA` banks.
/// @satisfies VICTORIOS-ARCH-MCA-001-02
struct McaScanSummary {
    /// @brief Clamped count of scanned banks (`0..kMcaMaxBanks`).
    uint8_t bankCount { 0U };
    /// @brief Number of banks reporting a valid fault.
    uint8_t validFaultCount { 0U };
    /// @brief True when at least one valid bank reports `UC == 1`.
    bool uncorrectedFound { false };
    /// @brief True when `IA32_MCG_STATUS.RIPV` (bit 0) is set.
    bool restartIpValid { false };
    /// @brief First uncorrected fault, or otherwise the first valid fault.
    McaDecodedFault firstFault {};
};

/// @brief Classify a 16-bit architectural `MCA` compound error code.
/// @param mcaCode Low 16 bits of `IA32_MCi_STATUS`.
/// @return High-level hardware fault domain.
/// @satisfies VICTORIOS-ARCH-MCA-001-02
constexpr McaFaultCategory classifyMcaErrorCode(uint16_t mcaCode) noexcept
{
    const uint32_t code = static_cast<uint32_t>(mcaCode);
    if ((code >= 0x0080U) && (code <= 0x00FFU))
        return McaFaultCategory::MemoryController;
    if ((code >= 0x0100U) && (code <= 0x01FFU))
        return McaFaultCategory::CacheHierarchy;
    if ((code >= 0x0800U) && (code <= 0x0FFFU))
        return McaFaultCategory::BusInterconnect;
    if (code == 0x0400U)
        return McaFaultCategory::InternalTimer;
    if ((code == 0x0402U) || (code == 0x0406U))
        return McaFaultCategory::ThermalOrPower;
    return McaFaultCategory::Unclassified;
}

/// @brief Decode raw `IA32_MCi_{STATUS,ADDR,MISC}` registers into a structured fault record.
/// @param bank Zero-based `MCA` bank index.
/// @param status Raw `IA32_MCi_STATUS` register value.
/// @param addr Raw `IA32_MCi_ADDR` register value.
/// @param misc Raw `IA32_MCi_MISC` register value.
/// @param out Receives the decoded fault record (cleared when `VAL == 0`).
/// @return True when `VAL` is set and a fault was decoded.
/// @satisfies VICTORIOS-ARCH-MCA-001-02
constexpr bool decodeMcaBank(uint8_t bank, uint64_t status, uint64_t addr, uint64_t misc, McaDecodedFault& out) noexcept
{
    out.bank                    = bank;
    out.category                = McaFaultCategory::None;
    out.mcaCode                 = 0U;
    out.modelCode               = 0U;
    out.address                 = 0ULL;
    out.misc                    = 0ULL;
    out.valid                   = false;
    out.uncorrected             = false;
    out.overflow                = false;
    out.processorContextCorrupt = false;
    out.addressValid            = false;
    out.miscValid               = false;
    if ((status & kMciStatusVal) == 0ULL)
        return false;
    out.valid                   = true;
    out.uncorrected             = (status & kMciStatusUc) != 0ULL;
    out.overflow                = (status & kMciStatusOver) != 0ULL;
    out.processorContextCorrupt = (status & kMciStatusPcc) != 0ULL;
    out.addressValid            = (status & kMciStatusAddrv) != 0ULL;
    out.miscValid               = (status & kMciStatusMiscv) != 0ULL;
    out.mcaCode                 = static_cast<uint16_t>(status & 0xFFFFULL);
    out.modelCode               = static_cast<uint16_t>((status >> 16U) & 0xFFFFULL);
    out.category                = classifyMcaErrorCode(out.mcaCode);
    out.address                 = out.addressValid ? addr : 0ULL;
    out.misc                    = out.miscValid ? misc : 0ULL;
    return true;
}

/// @brief Scan all implemented `MCA` banks up to `kMcaMaxBanks` and pick the primary fault.
/// @tparam Msr Provider exposing `static uint64_t readMsr(uint32_t msr) noexcept`.
/// @param out Receives aggregate bank counts and the highest-severity fault.
/// @return True when at least one valid fault bank was discovered.
/// @satisfies VICTORIOS-ARCH-MCA-001-03
template <typename Msr> bool scanMcaBanks(McaScanSummary& out) noexcept
{
    out.bankCount                          = 0U;
    out.validFaultCount                    = 0U;
    out.uncorrectedFound                   = false;
    out.restartIpValid                     = false;
    out.firstFault.bank                    = 0U;
    out.firstFault.category                = McaFaultCategory::None;
    out.firstFault.mcaCode                 = 0U;
    out.firstFault.modelCode               = 0U;
    out.firstFault.address                 = 0ULL;
    out.firstFault.misc                    = 0ULL;
    out.firstFault.valid                   = false;
    out.firstFault.uncorrected             = false;
    out.firstFault.overflow                = false;
    out.firstFault.processorContextCorrupt = false;
    out.firstFault.addressValid            = false;
    out.firstFault.miscValid               = false;
    const uint64_t rawCap                  = Msr::readMsr(kMsrMcgCap);
    const uint64_t rawCnt                  = rawCap & 0xFFULL;
    const uint8_t banks                    = (rawCnt > kMcaMaxBanks) ? kMcaMaxBanks : static_cast<uint8_t>(rawCnt);
    const uint64_t mcgStat                 = Msr::readMsr(kMsrMcgStatus);
    out.bankCount                          = banks;
    out.restartIpValid                     = (mcgStat & 1ULL) != 0ULL;
    for (uint8_t i = 0U; i < banks; ++i) {
        const uint32_t base   = kMsrMcBankBase + (static_cast<uint32_t>(i) * 4U);
        const uint64_t status = Msr::readMsr(base + 1U);
        if ((status & kMciStatusVal) == 0ULL)
            continue;
        const uint64_t addr = ((status & kMciStatusAddrv) != 0ULL) ? Msr::readMsr(base + 2U) : 0ULL;
        const uint64_t misc = ((status & kMciStatusMiscv) != 0ULL) ? Msr::readMsr(base + 3U) : 0ULL;
        ++out.validFaultCount;
        const bool isUncorr  = (status & kMciStatusUc) != 0ULL;
        const bool takeFirst = (out.validFaultCount == 1U) || (isUncorr && !out.uncorrectedFound);
        if (takeFirst) {
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - bank and status pre-validated above
            (void)decodeMcaBank(i, status, addr, misc, out.firstFault);
        }
        if (isUncorr)
            out.uncorrectedFound = true;
    }
    return out.validFaultCount > 0U;
}

/// @brief Clear valid corrected error banks and drop `IA32_MCG_STATUS.MCIP`.
/// @tparam Msr Provider exposing `readMsr` and `writeMsr`.
/// @param bankCount Clamped number of `MCA` banks (`<= kMcaMaxBanks`).
/// @satisfies VICTORIOS-ARCH-MCA-001-03
template <typename Msr> void clearCorrectedMcaBanks(uint8_t bankCount) noexcept
{
    const uint8_t limit = bankCount > kMcaMaxBanks ? kMcaMaxBanks : bankCount;
    for (uint8_t i = 0U; i < limit; ++i) {
        const uint32_t statusMsr = kMsrMcBankBase + (static_cast<uint32_t>(i) * 4U) + 1U;
        Msr::writeMsr(statusMsr, 0ULL);
    }
    const uint64_t mcgStat = Msr::readMsr(kMsrMcgStatus);
    Msr::writeMsr(kMsrMcgStatus, mcgStat & ~kMcgStatusMcip);
}

/// @brief Native x86_64 `MSR` reader and writer isolating raw `rdmsr`/`wrmsr` instructions (TCB).
/// @satisfies VICTORIOS-ARCH-MCA-001-03
struct X86McaMsr final {
    /// @brief Read one 64-bit model-specific register via `rdmsr`.
    /// @param msr Thirty-two-bit architectural `MSR` address.
    /// @return Concatenated `(edx << 32) | eax`, or zero on hosted test builds.
    static inline uint64_t readMsr(uint32_t msr) noexcept
    {
#if defined(__x86_64__) && (__STDC_HOSTED__ == 0)
        uint32_t lo = 0U;
        uint32_t hi = 0U;
        asm volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));
        return (static_cast<uint64_t>(hi) << 32U) | static_cast<uint64_t>(lo);
#else
        (void)msr;
        return 0ULL;
#endif
    }

    /// @brief Write one 64-bit model-specific register via `wrmsr`.
    /// @param msr Thirty-two-bit architectural `MSR` address.
    /// @param val Sixty-four-bit value written into `(edx:eax)`.
    static inline void writeMsr(uint32_t msr, uint64_t val) noexcept
    {
#if defined(__x86_64__) && (__STDC_HOSTED__ == 0)
        const uint32_t lo = static_cast<uint32_t>(val);
        const uint32_t hi = static_cast<uint32_t>(val >> 32U);
        asm volatile("wrmsr" : : "a"(lo), "d"(hi), "c"(msr) : "memory");
#else
        (void)msr;
        (void)val;
#endif
    }
};

} // namespace victorios::arch::x86_64
