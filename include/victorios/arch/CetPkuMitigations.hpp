#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Hardware `CET`, `PKU`, `MD_CLEAR`, and speculation-barrier configuration helpers.
namespace victorios::arch {

/// @brief `CR4.CET` enable bit enabling shadow stacks and indirect branch tracking.
/// @satisfies VICTORIOS-ARCH-002-01
inline constexpr uint64_t kCr4CetBit = 1ULL << 23U;

/// @brief `IA32_SPEC_CTRL` bit enabling `IBRS`/`eIBRS`.
/// @satisfies VICTORIOS-ARCH-002-01
inline constexpr uint64_t kSpecCtrlIbrs = 1ULL << 0U;

/// @brief `IA32_SPEC_CTRL` bit enabling `STIBP`.
/// @satisfies VICTORIOS-ARCH-002-01
inline constexpr uint64_t kSpecCtrlStibp = 1ULL << 1U;

/// @brief `IA32_U_CET` / `IA32_S_CET` shadow-stack enable bit.
/// @satisfies VICTORIOS-ARCH-002-01
inline constexpr uint64_t kCetMsrShstkEn = 1ULL << 0U;

/// @brief `IA32_U_CET` / `IA32_S_CET` indirect-branch-tracking enable bit.
/// @satisfies VICTORIOS-ARCH-002-01
inline constexpr uint64_t kCetMsrEndbrEn = 1ULL << 2U;

/// @brief Detected `x86_64` hardware exploit-mitigation flags from `CPUID` leaf `7`, subleaf `0`.
/// @satisfies VICTORIOS-ARCH-002-01
struct CpuMitigationCaps {
    /// @brief True when `CET` shadow stacks (`SHSTK`) are supported.
    bool cetShstk { false };
    /// @brief True when `CET` indirect branch tracking (`IBT`) is supported.
    bool cetIbt { false };
    /// @brief True when memory protection keys (`PKU`) are supported.
    bool pku { false };
    /// @brief True when `VERW` buffer clearing (`MD_CLEAR`) is supported.
    bool mdClear { false };
    /// @brief True when `IBRS` and `IBPB` speculation control are supported.
    bool ibrs { false };
    /// @brief True when `STIBP` cross-thread branch isolation is supported.
    bool stibp { false };
};

/// @brief Decode `CPUID.(EAX=7, ECX=0)` register outputs into `CpuMitigationCaps`.
/// @param ebx7 Output `EBX` register from `CPUID` leaf `7`, subleaf `0`.
/// @param ecx7 Output `ECX` register from `CPUID` leaf `7`, subleaf `0`.
/// @param edx7 Output `EDX` register from `CPUID` leaf `7`, subleaf `0`.
/// @return Decoded `CpuMitigationCaps` capability flags.
/// @satisfies VICTORIOS-ARCH-002-01
constexpr CpuMitigationCaps detectCpuMitigations(uint32_t ebx7, uint32_t ecx7, uint32_t edx7) noexcept
{
    (void)ebx7;
    CpuMitigationCaps caps {};
    caps.pku      = (ecx7 & (1U << 3U)) != 0U;
    caps.cetShstk = (ecx7 & (1U << 7U)) != 0U;
    caps.mdClear  = (edx7 & (1U << 10U)) != 0U;
    caps.cetIbt   = (edx7 & (1U << 20U)) != 0U;
    caps.ibrs     = (edx7 & (1U << 26U)) != 0U;
    caps.stibp    = (edx7 & (1U << 27U)) != 0U;
    return caps;
}

/// @brief Compute the `IA32_SPEC_CTRL` `MSR` value gated by detected hardware capabilities.
/// @param caps Detected CPU mitigation flags.
/// @param harden True to enable hardened speculation barriers.
/// @return `IA32_SPEC_CTRL` bitmask containing only supported bits.
/// @satisfies VICTORIOS-ARCH-002-01
constexpr uint64_t computeSpecCtrlMsr(const CpuMitigationCaps& caps, bool harden) noexcept
{
    if (!harden) {
        return 0ULL;
    }
    uint64_t val = 0ULL;
    if (caps.ibrs) {
        val |= kSpecCtrlIbrs;
    }
    if (caps.stibp) {
        val |= kSpecCtrlStibp;
    }
    return val;
}

/// @brief Update a 32-bit `PKRU` protection-key mask for key slot `keyId` (`0..15`).
/// @param pkru Mutable `PKRU` register image.
/// @param keyId Protection key index in `[0, 15]`.
/// @param disableAccess True to set the access-disable (`AD`) bit for `keyId`.
/// @param disableWrite True to set the write-disable (`WD`) bit for `keyId`.
/// @return True when `keyId` was valid and `pkru` updated.
/// @satisfies VICTORIOS-ARCH-002-01
constexpr bool applyPkruKey(uint32_t& pkru, uint8_t keyId, bool disableAccess, bool disableWrite) noexcept
{
    if (keyId >= 16U) {
        return false;
    }
    const uint32_t shift = static_cast<uint32_t>(keyId) * 2U;
    const uint32_t clear = ~(0x3U << shift);
    uint32_t bits        = 0U;
    if (disableAccess) {
        bits |= 0x1U;
    }
    if (disableWrite) {
        bits |= 0x2U;
    }
    pkru = (pkru & clear) | (bits << shift);
    return true;
}

/// @brief Build `IA32_CET` `MSR` and `CR4.CET` enable masks from detected CPU capabilities.
/// @param caps Detected CPU mitigation flags.
/// @param enableShstk True to request shadow stacks when supported.
/// @param enableIbt True to request indirect-branch tracking when supported.
/// @param outCr4Mask Output `CR4` bitmask (`kCr4CetBit` when any `CET` feature enabled).
/// @return `IA32_S_CET`/`IA32_U_CET` bitmask containing only supported bits.
/// @satisfies VICTORIOS-ARCH-002-01
constexpr uint64_t buildCetConfig(
    const CpuMitigationCaps& caps, bool enableShstk, bool enableIbt, uint64_t& outCr4Mask) noexcept
{
    uint64_t msr = 0ULL;
    if (enableShstk && caps.cetShstk) {
        msr |= kCetMsrShstkEn;
    }
    if (enableIbt && caps.cetIbt) {
        msr |= kCetMsrEndbrEn;
    }
    outCr4Mask = (msr != 0ULL) ? kCr4CetBit : 0ULL;
    return msr;
}

} // namespace victorios::arch
