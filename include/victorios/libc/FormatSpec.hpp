#pragma once

#include "victorios/libc/StdlibOps.hpp"
#include "victorios/libc/StringOps.hpp"

#include <stdarg.h> // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C ABI
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

/// @brief Freestanding `printf` format-spec parser and numeric emitters.
namespace victorios::libc {

/// @brief Alias for C variadic argument list.
using VarArgs = va_list; // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C ABI

/// @brief Length modifier tags shared by `formatPrintf` and `parseScanf`.
/// @satisfies POSIX-2024-STR-001-20
enum class LengthMod : uint8_t {
    /// @brief No explicit length modifier.
    None = 0U,
    /// @brief `hh` length modifier for `char`.
    Char = 1U,
    /// @brief `h` length modifier for `short`.
    Short = 2U,
    /// @brief `l` length modifier for `long` or wide types.
    Long = 3U,
    /// @brief `ll` length modifier for `long long`.
    LongLong = 4U,
    /// @brief `z` length modifier for `size_t`.
    SizeT = 5U,
    /// @brief `t` length modifier for `ptrdiff_t`.
    PtrDiffT = 6U,
    /// @brief `j` length modifier for `intmax_t`.
    IntMax = 7U,
    /// @brief `L` length modifier for `long double`.
    LongDouble = 8U
};

/// @brief Internal formatting helpers for `formatPrintf` and `parseScanf`.
namespace detail {

/// @brief Saturating maximum signed 32-bit character count returned by `formatPrintf`.
inline constexpr int kMaxPrintfCount = 2147483647;

/// @brief Parsed `printf` conversion specification.
/// @satisfies POSIX-2024-STR-001-20
struct PrintfSpec {
    /// @brief Left-justification flag (`-`).
    bool leftAlign { false };
    /// @brief Always emit sign flag (`+`).
    bool plusSign { false };
    /// @brief Space sign prefix flag (` `).
    bool spaceSign { false };
    /// @brief Alternate form flag (`#`).
    bool altForm { false };
    /// @brief Zero-padding flag (`0`).
    bool zeroPad { false };
    /// @brief Minimum field width.
    int width { 0 };
    /// @brief Requested precision, or `-1` when omitted.
    int precision { -1 };
    /// @brief Parsed length modifier.
    LengthMod lenMod { LengthMod::None };
    /// @brief Conversion specifier character.
    char spec { '\0' };
};

/// @brief Numeric payload for `emitInteger`.
/// @satisfies POSIX-2024-STR-001-20
struct IntFormatArgs {
    /// @brief Unsigned magnitude to format.
    uint64_t mag { 0ULL };
    /// @brief True when a negative sign applies.
    bool negative { false };
    /// @brief Numeric radix (`8`, `10`, or `16`).
    unsigned int base { 10U };
    /// @brief True for uppercase hexadecimal digits.
    bool uppercase { false };
};

/// @brief Normalised binary floating-point payload for `emitHexFloat`.
/// @satisfies POSIX-2024-STR-001-20
struct HexFloatArgs {
    /// @brief True when the value is negative.
    bool negative { false };
    /// @brief Mantissa bits (top bit at `mantBits - 1`), or zero.
    uint64_t mant { 0ULL };
    /// @brief Mantissa width (`53` for `double`, `64` for `long double`).
    int mantBits { 53 };
    /// @brief Binary exponent of the leading bit.
    int exp { 0 };
    /// @brief True for `%A` uppercase output.
    bool upper { false };
};

/// @brief Formatted hexadecimal-float components ready for padded emission.
/// @satisfies POSIX-2024-STR-001-20
struct HexFloatText {
    /// @brief Leading hex digit character.
    char leadCh { '0' };
    /// @brief Fractional hex digits.
    char fracBuf[20] {};
    /// @brief Number of significant fractional digits in `fracBuf`.
    int sigFrac { 0 };
    /// @brief Extra trailing zero digits to emit.
    int trailZeros { 0 };
    /// @brief Printed binary exponent value.
    int printedExp { 0 };
};

/// @brief Formatting options for decimal floating-point body rendering.
/// @satisfies POSIX-2024-STR-001-20
struct DoubleBodyOpt {
    /// @brief Effective precision.
    int prec { 6 };
    /// @brief True for uppercase `E`/`F`/`G`.
    bool upper { false };
    /// @brief True for `#` alternate form.
    bool altForm { false };
    /// @brief True to strip trailing fractional zeros (`%g`/`%G`).
    bool stripZeros { false };
};

/// @brief Add `delta` emitted characters to `total` without signed integer overflow.
/// @param total Running emitted character counter.
/// @param delta Positive character count to add.
/// @satisfies POSIX-2024-STR-001-20
inline void addEmitted(int& total, int delta = 1) noexcept
{
    if (delta <= 0)
        return;
    if (total > kMaxPrintfCount - delta)
        total = kMaxPrintfCount;
    else
        total += delta;
}

/// @brief Emit `count` copies of character `ch` using `emit`.
/// @tparam EmitFn Callable taking `char`.
/// @param emit Character sink callback.
/// @param ch Character to emit.
/// @param count Repeat count.
/// @param total Running emitted character counter.
/// @satisfies POSIX-2024-STR-001-20
template <typename EmitFn> inline void emitPad(EmitFn& emit, char ch, int count, int& total) noexcept
{
    for (int i = 0; i < count; ++i) {
        emit(ch);
        addEmitted(total);
    }
}

/// @brief Emit a single character and increment `total`.
/// @tparam EmitFn Callable taking a character.
/// @tparam CharT Character type.
/// @param emit Character sink callback.
/// @param ch Character to emit.
/// @param total Running emitted character counter.
/// @satisfies POSIX-2024-STR-001-20
template <typename EmitFn, typename CharT> inline void emitOne(EmitFn& emit, CharT ch, int& total) noexcept
{
    emit(ch);
    addEmitted(total);
}

/// @brief Emit `len` characters from `data` with optional width padding.
/// @tparam EmitFn Callable taking a character.
/// @tparam CharT Element type of `data`.
/// @param emit Character sink callback.
/// @param data Source character array.
/// @param len Element count to emit.
/// @param sp Specification providing `width` and `leftAlign`.
/// @param total Running emitted character counter.
/// @satisfies POSIX-2024-STR-001-20
template <typename EmitFn, typename CharT>
inline void emitPaddedSlice(EmitFn& emit, const CharT* data, size_t len, const PrintfSpec& sp, int& total) noexcept
{
    const int clamped = len > static_cast<size_t>(kMaxPrintfCount) ? kMaxPrintfCount : static_cast<int>(len);
    const int pad     = (sp.width > clamped) ? (sp.width - clamped) : 0;
    if (!sp.leftAlign)
        emitPad(emit, ' ', pad, total);
    for (size_t i = 0U; i < len; ++i)
        emitOne(emit, data[i], total);
    if (sp.leftAlign)
        emitPad(emit, ' ', pad, total);
}

/// @brief Resolve the sign prefix character (`-`, `+`, space, or `\0`).
/// @param negative True when negative.
/// @param sp Format specification flags.
/// @return Sign character or `\0`.
/// @satisfies POSIX-2024-STR-001-27
constexpr char selectSignChar(bool negative, const PrintfSpec& sp) noexcept
{
    if (negative)
        return '-';
    if (sp.plusSign)
        return '+';
    if (sp.spaceSign)
        return ' ';
    return '\0';
}

/// @brief Format unsigned decimal digits in reverse order into `digits`.
/// @param mag Non-zero unsigned value.
/// @param digits Output buffer of at least 64 bytes.
/// @return Number of digits written.
/// @satisfies POSIX-2024-STR-001-27
inline int formatDecDigitsRev(uint64_t mag, char* digits) noexcept
{
    static constexpr char kDigitPairs[201] = "0001020304050607080910111213141516171819"
                                             "2021222324252627282930313233343536373839"
                                             "4041424344454647484950515253545556575859"
                                             "6061626364656667686970717273747576777879"
                                             "8081828384858687888990919293949596979899";
    int dlen                               = 0;
    while (mag >= 100ULL) {
        const uint64_t rem = (mag % 100ULL) * 2ULL;
        mag /= 100ULL;
        digits[dlen++] = kDigitPairs[rem + 1U];
        digits[dlen++] = kDigitPairs[rem];
    }
    if (mag >= 10ULL) {
        const uint64_t idx = mag * 2ULL;
        digits[dlen++]     = kDigitPairs[idx + 1U];
        digits[dlen++]     = kDigitPairs[idx];
    } else {
        digits[dlen++] = static_cast<char>(static_cast<unsigned long>('0') + mag);
    }
    return dlen;
}

/// @brief Format `num.mag` in `num.base` into reversed `digits` buffer.
/// @param num Integer payload.
/// @param precision Precision (`0` suppresses `'0'` when `mag == 0`).
/// @param digits Output buffer of at least 64 bytes.
/// @return Number of digits written.
/// @satisfies POSIX-2024-STR-001-27
inline int formatIntDigitsRev(const IntFormatArgs& num, int precision, char* digits) noexcept
{
    if (num.mag == 0ULL) {
        if (precision == 0)
            return 0;
        digits[0] = '0';
        return 1;
    }
    if (num.base == 10U)
        return formatDecDigitsRev(num.mag, digits);
    const char* table = num.uppercase ? "0123456789ABCDEF" : "0123456789abcdef";
    uint64_t mag      = num.mag;
    int dlen          = 0;
    while (mag > 0ULL) {
        digits[dlen++] = table[mag % num.base];
        mag /= num.base;
    }
    return dlen;
}

/// @brief Populate sign and alternate-form prefix (`-`, `+`, ` `, `0`, `0x`, `0X`).
/// @param num Integer payload.
/// @param sp Format specification flags.
/// @param digits Reversed digit buffer.
/// @param dlen Digit count in `digits`.
/// @param prefix Output buffer of at least 3 bytes.
/// @return Number of prefix bytes written.
/// @satisfies POSIX-2024-STR-001-27
inline int buildIntPrefix(
    const IntFormatArgs& num, const PrintfSpec& sp, const char* digits, int dlen, char* prefix) noexcept
{
    int plen          = 0;
    const char signCh = selectSignChar(num.negative, sp);
    if (signCh != '\0')
        prefix[plen++] = signCh;
    if (!sp.altForm)
        return plen;
    if ((num.base == 8U) && ((dlen == 0) || (digits[dlen - 1] != '0')))
        prefix[plen++] = '0';
    else if ((num.base == 16U) && (dlen > 0) && !((dlen == 1) && (digits[0] == '0'))) {
        prefix[plen++] = '0';
        prefix[plen++] = num.uppercase ? 'X' : 'x';
    }
    // else: intentionally unhandled
    return plen;
}

/// @brief Emit a formatted signed or unsigned integer with padding and prefix.
/// @tparam EmitFn Callable taking `char`.
/// @param emit Character sink callback.
/// @param num Integer magnitude, sign, base, and case.
/// @param sp Parsed format flags, width, and precision.
/// @param total Running emitted character counter.
/// @satisfies POSIX-2024-STR-001-27
template <typename EmitFn>
inline void emitInteger(EmitFn& emit, const IntFormatArgs& num, const PrintfSpec& sp, int& total) noexcept
{
    char digits[64] {};
    const int dlen = formatIntDigitsRev(num, sp.precision, digits);
    char prefix[3] {};
    const int plen = buildIntPrefix(num, sp, digits, dlen, prefix);

    const int zeroPrec = (sp.precision > dlen) ? (sp.precision - dlen) : 0;
    const int64_t contentLen64
        = static_cast<int64_t>(plen) + static_cast<int64_t>(zeroPrec) + static_cast<int64_t>(dlen);
    const int64_t padLen64
        = (static_cast<int64_t>(sp.width) > contentLen64) ? (static_cast<int64_t>(sp.width) - contentLen64) : 0LL;
    const int padLen      = padLen64 > kMaxPrintfCount ? kMaxPrintfCount : static_cast<int>(padLen64);
    const bool useZeroPad = sp.zeroPad && !sp.leftAlign && (sp.precision < 0);

    if (!sp.leftAlign && !useZeroPad)
        emitPad(emit, ' ', padLen, total);
    for (int i = 0; i < plen; ++i)
        emitOne(emit, prefix[i], total);
    if (useZeroPad)
        emitPad(emit, '0', padLen, total);
    emitPad(emit, '0', zeroPrec, total);
    for (int i = dlen - 1; i >= 0; --i)
        emitOne(emit, digits[i], total);
    if (sp.leftAlign)
        emitPad(emit, ' ', padLen, total);
}

/// @brief Parse an optional length modifier (`hh`, `h`, `l`, `ll`, `z`, `t`, `j`, `L`).
/// @tparam CharT Format string character type.
/// @param fmt Format cursor; advanced past the modifier.
/// @return Parsed `LengthMod`.
/// @satisfies POSIX-2024-STR-001-27
template <typename CharT> inline LengthMod parseLengthMod(const CharT*& fmt) noexcept
{
    if (*fmt == 'h') {
        ++fmt;
        if (*fmt == 'h') {
            ++fmt;
            return LengthMod::Char;
        }
        return LengthMod::Short;
    }
    if (*fmt == 'l') {
        ++fmt;
        if (*fmt == 'l') {
            ++fmt;
            return LengthMod::LongLong;
        }
        return LengthMod::Long;
    }
    const char c = static_cast<char>(*fmt);
    if ((c == 'z') || (c == 't') || (c == 'j') || (c == 'L')) {
        ++fmt;
        return c == 'z' ? LengthMod::SizeT
                        : (c == 't' ? LengthMod::PtrDiffT : (c == 'j' ? LengthMod::IntMax : LengthMod::LongDouble));
    }
    return LengthMod::None;
}

/// @brief Parse saturating non-negative decimal width or precision digits.
/// @tparam CharT Format string character type.
/// @param fmt Format cursor; advanced past consumed digits.
/// @return Saturating parsed integer in `[0, kMaxPrintfCount]`.
/// @satisfies POSIX-2024-STR-001-27
template <typename CharT> inline int parsePrintfDigits(const CharT*& fmt) noexcept
{
    int64_t val = 0LL;
    while ((isDigit(static_cast<uint8_t>(*fmt)) != 0)) {
        val = val * 10LL + static_cast<int64_t>(*fmt - '0');
        if (val > kMaxPrintfCount)
            val = kMaxPrintfCount;
        ++fmt;
    }
    return static_cast<int>(val);
}

/// @brief Parse `printf` flag characters (`-`, `+`, ` `, `#`, `0`) into `sp`.
/// @tparam CharT Format string character type.
/// @param fmt Format cursor; advanced past flags.
/// @param sp Specification updated with parsed flags.
/// @satisfies POSIX-2024-STR-001-27
template <typename CharT> inline void parsePrintfFlags(const CharT*& fmt, PrintfSpec& sp) noexcept
{
    for (;; ++fmt) {
        if (*fmt == '-')
            sp.leftAlign = true;
        else if (*fmt == '+')
            sp.plusSign = true;
        else if (*fmt == ' ')
            sp.spaceSign = true;
        else if (*fmt == '#')
            sp.altForm = true;
        else if (*fmt == '0')
            sp.zeroPad = true;
        else
            break;
    }
}

/// @brief Parse flags, width, precision, length modifier, and specifier after `%`.
/// @tparam CharT Format string character type.
/// @param fmt Format cursor positioned after `%`.
/// @param sp Output parsed specification.
/// @param args Active variadic argument list for `*` width/precision.
/// @return True when a non-null specifier was parsed.
/// @satisfies POSIX-2024-STR-001-27
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - consumes variadic args via va_arg
template <typename CharT> inline bool parsePrintfSpec(const CharT*& fmt, PrintfSpec& sp, VarArgs& args) noexcept
{
    sp = PrintfSpec {};
    parsePrintfFlags(fmt, sp);
    if (*fmt == '*') {
        ++fmt;
        const int w = va_arg(args, int);
        if (w < 0) {
            sp.leftAlign       = true;
            const int64_t negW = -static_cast<int64_t>(w);
            sp.width           = negW > kMaxPrintfCount ? kMaxPrintfCount : static_cast<int>(negW);
        } else {
            sp.width = w;
        }
    } else {
        sp.width = parsePrintfDigits(fmt);
    }
    if (*fmt == '.') {
        ++fmt;
        if (*fmt == '*') {
            ++fmt;
            const int p  = va_arg(args, int);
            sp.precision = p < 0 ? -1 : p;
        } else {
            sp.precision = parsePrintfDigits(fmt);
        }
    }
    sp.lenMod = parseLengthMod(fmt);
    if (*fmt == '\0')
        return false;
    sp.spec = static_cast<char>(*fmt++);
    return true;
}

/// @brief Store a signed integer into a destination pointer selected by `lenMod`.
/// @param dst Pointer argument popped from variadic args.
/// @param lenMod Parsed length modifier.
/// @param val Signed 64-bit parsed value.
/// @satisfies POSIX-2024-STR-001-27
inline void storeSignedScanf(void* dst, LengthMod lenMod, int64_t val) noexcept
{
    switch (lenMod) {
    case LengthMod::Char:
        *static_cast<signed char*>(dst) = static_cast<signed char>(val);
        break;
    case LengthMod::Short:
        *static_cast<short*>(dst) = static_cast<short>(val);
        break;
    case LengthMod::Long:
    case LengthMod::SizeT:
    case LengthMod::PtrDiffT:
    case LengthMod::IntMax:
        *static_cast<long*>(dst) = static_cast<long>(val);
        break;
    case LengthMod::LongLong:
        *static_cast<long long*>(dst) = static_cast<long long>(val);
        break;
    default:
        *static_cast<int*>(dst) = static_cast<int>(val);
        break;
    }
}

/// @brief Store an unsigned integer into a destination pointer selected by `lenMod`.
/// @param dst Pointer argument popped from variadic args.
/// @param lenMod Parsed length modifier.
/// @param val Unsigned 64-bit parsed value.
/// @satisfies POSIX-2024-STR-001-28
inline void storeUnsignedScanf(void* dst, LengthMod lenMod, uint64_t val) noexcept
{
    switch (lenMod) {
    case LengthMod::Char:
        *static_cast<unsigned char*>(dst) = static_cast<unsigned char>(val);
        break;
    case LengthMod::Short:
        *static_cast<unsigned short*>(dst) = static_cast<unsigned short>(val);
        break;
    case LengthMod::Long:
    case LengthMod::SizeT:
    case LengthMod::PtrDiffT:
    case LengthMod::IntMax:
        *static_cast<unsigned long*>(dst) = static_cast<unsigned long>(val);
        break;
    case LengthMod::LongLong:
        *static_cast<unsigned long long*>(dst) = static_cast<unsigned long long>(val);
        break;
    default:
        *static_cast<unsigned int*>(dst) = static_cast<unsigned int>(val);
        break;
    }
}

/// @brief Parsed `scanf` conversion specification.
/// @satisfies POSIX-2024-STR-001-28
struct ScanfSpec {
    /// @brief Assignment suppression flag (`*`).
    bool suppress { false };
    /// @brief Dynamic allocation flag (`m`).
    bool allocateBuf { false };
    /// @brief Maximum field width, or `0` when unbounded.
    size_t width { 0U };
    /// @brief Parsed length modifier.
    LengthMod lenMod { LengthMod::None };
    /// @brief Conversion specifier character.
    char spec { '\0' };
};

/// @brief Outcome of one `scanf` conversion step.
/// @satisfies POSIX-2024-STR-001-28
enum class ScanfStatus : uint8_t {
    /// @brief Conversion succeeded; continue format loop.
    Continue = 0U,
    /// @brief Matching failure; return `assigned`.
    StopMatch = 1U,
    /// @brief Input or allocation failure; return `assigned > 0 ? assigned : -1`.
    StopEof = 2U
};

/// @brief Parse `scanf` modifiers, width, length modifier, and specifier after `%`.
/// @param fmt Format cursor positioned after `%`.
/// @param out Output parsed specification.
/// @return True when a non-null specifier was parsed.
/// @satisfies POSIX-2024-STR-001-28
inline bool parseScanfSpec(const char*& fmt, ScanfSpec& out) noexcept
{
    out.suppress    = false;
    out.allocateBuf = false;
    out.width       = 0U;
    out.lenMod      = LengthMod::None;
    out.spec        = '\0';
    if (*fmt == '*') {
        out.suppress = true;
        ++fmt;
    }
    if (*fmt == 'm') {
        out.allocateBuf = true;
        ++fmt;
    }
    constexpr size_t kMaxScanfWidth = ~static_cast<size_t>(0U) / 10U - 1U;
    while ((isDigit(static_cast<uint8_t>(*fmt)) != 0)) {
        const size_t digit = static_cast<size_t>(*fmt - '0');
        out.width          = (out.width <= kMaxScanfWidth) ? (out.width * 10U + digit) : ~static_cast<size_t>(0U);
        ++fmt;
    }
    if (*fmt == 'm') {
        out.allocateBuf = true;
        ++fmt;
    }
    out.lenMod = parseLengthMod(fmt);
    if (*fmt == '\0')
        return false;
    out.spec = *fmt++;
    return true;
}

/// @brief Parse a `%[...]` scanset table starting after `[`.
/// @param fmt Format cursor positioned after `[`; advanced past `]`.
/// @param map Output 256-entry membership bitmap.
/// @param invert Output true when leading `^` negated the set.
/// @satisfies POSIX-2024-STR-001-28
inline void parseScanfScanset(const char*& fmt, bool map[256], bool& invert) noexcept
{
    invert = false;
    if (*fmt == '^') {
        invert = true;
        ++fmt;
    }
    if (*fmt == ']') {
        map[static_cast<uint8_t>(']')] = true;
        ++fmt;
    }
    while ((*fmt != '\0') && (*fmt != ']')) {
        const uint8_t start = static_cast<uint8_t>(*fmt++);
        if ((*fmt == '-') && (fmt[1] != '\0') && (fmt[1] != ']')) {
            ++fmt;
            const uint8_t end = static_cast<uint8_t>(*fmt++);
            for (uint8_t ch = start; ch <= end; ++ch) {
                map[ch] = true;
                if (ch == 255U)
                    break;
            }
        } else {
            map[start] = true;
        }
    }
    if (*fmt == ']')
        ++fmt;
}

/// @brief Test whether `spec` is an unsigned integer specifier (`u`, `o`, `x`, `X`).
/// @param spec Conversion character.
/// @return True for unsigned integer specifiers.
/// @satisfies POSIX-2024-STR-001-28
constexpr bool isUnsignedSpec(char spec) noexcept
{
    return (spec == 'u') || (spec == 'o') || (spec == 'x') || (spec == 'X');
}

/// @brief Store emitted character count for `%n` into a variadic pointer argument.
/// @param lenMod Parsed length modifier.
/// @param total Emitted character count.
/// @param args Active variadic argument list.
/// @satisfies POSIX-2024-STR-001-28
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - consumes variadic args via va_arg
inline void storePrintfCount(LengthMod lenMod, int total, VarArgs& args) noexcept
{
    void* raw = va_arg(args, void*);
    if (raw == nullptr)
        return;
    switch (lenMod) {
    case LengthMod::Char:
        *static_cast<signed char*>(raw) = static_cast<signed char>(total);
        break;
    case LengthMod::Short:
        *static_cast<short*>(raw) = static_cast<short>(total);
        break;
    case LengthMod::Long:
        *static_cast<long*>(raw) = static_cast<long>(total);
        break;
    case LengthMod::LongLong:
        *static_cast<long long*>(raw) = static_cast<long long>(total);
        break;
    case LengthMod::SizeT:
        *static_cast<size_t*>(raw) = static_cast<size_t>(total);
        break;
    case LengthMod::PtrDiffT:
        *static_cast<ptrdiff_t*>(raw) = static_cast<ptrdiff_t>(total);
        break;
    case LengthMod::IntMax:
        *static_cast<uintmax_t*>(raw) = static_cast<uintmax_t>(total);
        break;
    default:
        *static_cast<int*>(raw) = total;
        break;
    }
}

/// @brief Test whether `spec` is a decimal floating-point specifier (`f`, `F`, `e`, `E`, `g`, `G`).
/// @param spec Conversion character.
/// @return True for decimal float specifiers.
/// @satisfies POSIX-2024-STR-001-28
constexpr bool isDecFloatSpec(char spec) noexcept
{
    return (spec == 'f') || (spec == 'F') || (spec == 'e') || (spec == 'E') || (spec == 'g') || (spec == 'G');
}

} // namespace detail

} // namespace victorios::libc
