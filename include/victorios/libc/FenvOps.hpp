#pragma once

#include <stdint.h>

/// @brief Freestanding floating-point environment bit logic for x86-64 `fenv.h`.
namespace victorios::libc {

/// @brief x87 control-word exception mask bits.
inline constexpr uint16_t kX87ExcInvalid = 0x0001U;
/// @brief x87 divide-by-zero mask bit.
inline constexpr uint16_t kX87ExcDivZero = 0x0004U;
/// @brief x87 overflow mask bit.
inline constexpr uint16_t kX87ExcOverflow = 0x0008U;
/// @brief x87 underflow mask bit.
inline constexpr uint16_t kX87ExcUnderflow = 0x0010U;
/// @brief x87 precision mask bit.
inline constexpr uint16_t kX87ExcPrecision = 0x0020U;
/// @brief x87 all-exceptions mask.
inline constexpr uint16_t kX87ExcAll = 0x003FU;

/// @brief x87 rounding-control field shift.
inline constexpr unsigned kX87RoundShift = 10U;
/// @brief x87 round-to-nearest code.
inline constexpr uint16_t kX87RoundNearest = 0x0000U;
/// @brief x87 round-down code.
inline constexpr uint16_t kX87RoundDown = 0x0400U;
/// @brief x87 round-up code.
inline constexpr uint16_t kX87RoundUp = 0x0800U;
/// @brief x87 round-toward-zero code.
inline constexpr uint16_t kX87RoundZero = 0x0C00U;

/// @brief `MXCSR` exception flag bits (sticky status).
inline constexpr uint32_t kMxcsrExcInvalid = 0x0001U;
/// @brief `MXCSR` divide-by-zero flag bit.
inline constexpr uint32_t kMxcsrExcDivZero = 0x0004U;
/// @brief `MXCSR` overflow flag bit.
inline constexpr uint32_t kMxcsrExcOverflow = 0x0008U;
/// @brief `MXCSR` underflow flag bit.
inline constexpr uint32_t kMxcsrExcUnderflow = 0x0010U;
/// @brief `MXCSR` precision flag bit.
inline constexpr uint32_t kMxcsrExcPrecision = 0x0020U;
/// @brief `MXCSR` denormal flag bit.
inline constexpr uint32_t kMxcsrExcDenormal = 0x0040U;
/// @brief `MXCSR` all-exception flags mask.
inline constexpr uint32_t kMxcsrExcAll = 0x003FU;
/// @brief `MXCSR` exception mask bits (same positions as flags, shifted by 7).
inline constexpr uint32_t kMxcsrMaskShift = 7U;
/// @brief `MXCSR` all masks.
inline constexpr uint32_t kMxcsrMaskAll = 0x1F80U;
/// @brief `MXCSR` rounding-control shift.
inline constexpr unsigned kMxcsrRoundShift = 13U;
/// @brief `MXCSR` flush-to-zero bit.
inline constexpr uint32_t kMxcsrFlushZero = 0x8000U;
/// @brief `MXCSR` denormals-are-zero bit.
inline constexpr uint32_t kMxcsrDenormZero = 0x0040U;

/// @brief Combine x87 control word and `MXCSR` into the `POSIX` `fenv_t` bit layout.
/// @satisfies POSIX-2024-C17-001-102
struct FenvState {
    /// @brief Combined exception flags (FE_* bits).
    uint32_t flags { 0U };
    /// @brief Current rounding mode (FE_* round code).
    uint32_t round { 0U };
};

/// @brief FE_* exception flag bits in `fenv_t`.
inline constexpr uint32_t kFeInvalid = kMxcsrExcInvalid;
/// @brief FE_DIVBYZERO bit.
inline constexpr uint32_t kFeDivByZero = kMxcsrExcDivZero;
/// @brief FE_OVERFLOW bit.
inline constexpr uint32_t kFeOverflow = kMxcsrExcOverflow;
/// @brief FE_UNDERFLOW bit.
inline constexpr uint32_t kFeUnderflow = kMxcsrExcUnderflow;
/// @brief FE_INEXACT bit.
inline constexpr uint32_t kFeInexact = kMxcsrExcPrecision;
/// @brief All FE_* flags.
inline constexpr uint32_t kFeAllExcep = kMxcsrExcAll;

/// @brief FE_TONEAREST rounding code.
inline constexpr uint32_t kFeToNearest = 0U;
/// @brief FE_DOWNWARD rounding code.
inline constexpr uint32_t kFeDownward = 1U;
/// @brief FE_UPWARD rounding code.
inline constexpr uint32_t kFeUpward = 2U;
/// @brief FE_TOWARDZERO rounding code.
inline constexpr uint32_t kFeTowardZero = 3U;

/// @brief Extract the FE_* exception flags from an `MXCSR` value.
/// @param mxcsr Raw `MXCSR` register value.
/// @return FE_* flag bits.
/// @satisfies POSIX-2024-C17-001-102
constexpr uint32_t fenvFlagsFromMxcsr(uint32_t mxcsr) noexcept
{
    return mxcsr & kMxcsrExcAll;
}

/// @brief Extract the FE_* exception flags from an x87 control word.
/// @param cw Raw x87 control word.
/// @return FE_* flag bits (x87 status word mirrors the low control bits).
/// @satisfies POSIX-2024-C17-001-102
constexpr uint32_t fenvFlagsFromX87(uint16_t cw) noexcept
{
    return static_cast<uint32_t>(static_cast<unsigned int>(cw) & static_cast<unsigned int>(kX87ExcAll));
}

/// @brief Merge x87 and `MXCSR` flags into one FE_* set.
/// @param cw Raw x87 control word.
/// @param mxcsr Raw `MXCSR` value.
/// @return Combined FE_* flags.
/// @satisfies POSIX-2024-C17-001-102
constexpr uint32_t fenvMergeFlags(uint16_t cw, uint32_t mxcsr) noexcept
{
    return fenvFlagsFromX87(cw) | fenvFlagsFromMxcsr(mxcsr);
}

/// @brief Map an x87 rounding-control field to a FE_* round code.
/// @param cw Raw x87 control word.
/// @return FE_* rounding code.
/// @satisfies POSIX-2024-C17-001-102
constexpr uint32_t fenvRoundFromX87(uint16_t cw) noexcept
{
    const uint16_t rc = static_cast<uint16_t>((static_cast<unsigned int>(cw) >> kX87RoundShift) & 0x3U);
    return rc;
}

/// @brief Map an `MXCSR` rounding-control field to a FE_* round code.
/// @param mxcsr Raw `MXCSR` value.
/// @return FE_* rounding code.
/// @satisfies POSIX-2024-C17-001-102
constexpr uint32_t fenvRoundFromMxcsr(uint32_t mxcsr) noexcept
{
    return (mxcsr >> kMxcsrRoundShift) & 0x3U;
}

/// @brief Build an `MXCSR` value with the given FE_* flags raised and masks cleared.
/// @param mxcsr Current `MXCSR`.
/// @param flags FE_* flags to raise.
/// @return Updated `MXCSR`.
/// @satisfies POSIX-2024-C17-001-102
constexpr uint32_t fenvRaiseMxcsr(uint32_t mxcsr, uint32_t flags) noexcept
{
    return (mxcsr & ~kMxcsrMaskAll) | (flags & kMxcsrExcAll);
}

/// @brief Build an x87 control word with the given exception flags unmasked.
/// @param cw Current control word.
/// @param flags FE_* flags to unmask.
/// @return Updated control word.
/// @satisfies POSIX-2024-C17-001-102
constexpr uint16_t fenvRaiseX87(uint16_t cw, uint32_t flags) noexcept
{
    return static_cast<uint16_t>(
        static_cast<unsigned int>(cw) & ~static_cast<unsigned int>(static_cast<uint16_t>(flags & kX87ExcAll)));
}

/// @brief Set the `MXCSR` rounding field from a FE_* round code.
/// @param mxcsr Current `MXCSR`.
/// @param round FE_* rounding code.
/// @return Updated `MXCSR`.
/// @satisfies POSIX-2024-C17-001-102
constexpr uint32_t fenvSetRoundMxcsr(uint32_t mxcsr, uint32_t round) noexcept
{
    return (mxcsr & ~(0x3U << kMxcsrRoundShift)) | ((round & 0x3U) << kMxcsrRoundShift);
}

} // namespace victorios::libc
