#pragma once

#include "victorios/libc/StdlibOps.hpp"
#include "victorios/libc/StringOps.hpp"

#include <stdarg.h> // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C ABI
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

/// @brief Freestanding `printf` formatting and `scanf` parsing engines.
namespace victorios::libc {

/// @brief Alias for C variadic argument list.
using VarArgs = va_list; // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C ABI

/// @brief Length modifier tags shared by `formatPrintf` and `parseScanf`.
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

/// @brief Bundled input and `%m` heap callbacks for `parseScanf`.
/// @tparam GetFn Callable returning next `int` byte or `-1` on end of stream.
/// @tparam UngetFn Callable accepting one `int` byte to push back.
/// @tparam AllocFn Callable allocating `size_t` bytes for `%m` outputs.
/// @tparam FreeFn Callable releasing a pointer previously returned by `alloc`.
template <typename GetFn, typename UngetFn, typename AllocFn, typename FreeFn> struct ScanfIo {
    /// @brief Input byte callback.
    GetFn getc;
    /// @brief Pushback byte callback.
    UngetFn ungetc;
    /// @brief Heap allocator callback for `%m`.
    AllocFn alloc;
    /// @brief Heap deallocator callback for `%m` growth and failure cleanup.
    FreeFn freeFn;
};

/// @brief Construct a `ScanfIo` bundle with deduced callback types.
/// @tparam GetFn Callable returning next `int` byte or `-1`.
/// @tparam UngetFn Callable pushing back one `int` byte.
/// @tparam AllocFn Callable allocating `size_t` bytes.
/// @tparam FreeFn Callable releasing allocated pointers.
/// @param getc Input byte callback.
/// @param ungetc Pushback byte callback.
/// @param alloc Heap allocator callback.
/// @param freeFn Heap deallocator callback.
/// @return Populated `ScanfIo` bundle.
template <typename GetFn, typename UngetFn, typename AllocFn, typename FreeFn>
constexpr ScanfIo<GetFn, UngetFn, AllocFn, FreeFn> makeScanfIo(
    GetFn getc, UngetFn ungetc, AllocFn alloc, FreeFn freeFn) noexcept
{
    return ScanfIo<GetFn, UngetFn, AllocFn, FreeFn> { getc, ungetc, alloc, freeFn };
}

/// @brief Internal formatting helpers for `formatPrintf` and `parseScanf`.
namespace detail {

/// @brief Saturating maximum signed 32-bit character count returned by `formatPrintf`.
inline constexpr int kMaxPrintfCount = 2147483647;

/// @brief Parsed `printf` conversion specification.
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
struct HexFloatText {
    /// @brief Leading hex digit character.
    char leadCh { '0' };
    /// @brief Fractional hex digits.
    char fracBuf[20] { };
    /// @brief Number of significant fractional digits in `fracBuf`.
    int sigFrac { 0 };
    /// @brief Extra trailing zero digits to emit.
    int trailZeros { 0 };
    /// @brief Printed binary exponent value.
    int printedExp { 0 };
};

/// @brief Formatting options for decimal floating-point body rendering.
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
template <typename EmitFn>
inline void emitInteger(EmitFn& emit, const IntFormatArgs& num, const PrintfSpec& sp, int& total) noexcept
{
    char digits[64] { };
    const int dlen = formatIntDigitsRev(num, sp.precision, digits);
    char prefix[3] { };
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

/// @brief Round a binary mantissa to `keepBits` bits using round-to-nearest-even.
/// @param mant Raw mantissa bits.
/// @param mantBits Total bit width of `mant`.
/// @param keepBits Target bit width (`<= mantBits`).
/// @return Rounded mantissa shifted right by `mantBits - keepBits`.
constexpr uint64_t roundHexMantissa(uint64_t mant, int mantBits, int keepBits) noexcept
{
    const int drop = mantBits - keepBits;
    if (drop <= 0)
        return mant;
    const uint64_t r    = mant & ((1ULL << static_cast<unsigned int>(drop)) - 1ULL);
    uint64_t q          = mant >> static_cast<unsigned int>(drop);
    const uint64_t half = 1ULL << static_cast<unsigned int>((drop - 1));
    if ((r > half) || ((r == half) && ((q & 1ULL) != 0ULL)))
        ++q;
    return q;
}

/// @brief Extract nibble `index` (1-based) from rounded mantissa `q`.
/// @param q Rounded mantissa.
/// @param leadShift Bit shift of the leading nibble.
/// @param index 1-based fractional nibble index.
/// @return 4-bit nibble value.
constexpr unsigned int extractHexNibble(uint64_t q, int leadShift, int index) noexcept
{
    const int shift = leadShift - 4 * index;
    if (shift >= 0)
        return static_cast<unsigned int>((q >> static_cast<unsigned int>(shift)) & 0xFU);
    return (shift > -4) ? static_cast<unsigned int>((q << static_cast<unsigned int>((-shift))) & 0xFU) : 0U;
}

/// @brief Trim trailing zeros or compute zero padding for `HexFloatText`.
/// @param precision Requested precision, or `-1`.
/// @param out Hex float text to finalise.
inline void adjustHexFracTail(int precision, HexFloatText& out) noexcept
{
    if (precision < 0) {
        while ((out.sigFrac > 0) && (out.fracBuf[out.sigFrac - 1] == '0'))
            --out.sigFrac;
    } else if (precision > out.sigFrac) {
        out.trailZeros = precision - out.sigFrac;
    }
    // else: intentionally unhandled
}

/// @brief Build leading digit, fractional hex digits, and exponent for `emitHexFloat`.
/// @param hf Normalised hexadecimal float payload.
/// @param precision Requested hex fraction precision, or `-1`.
/// @param out Output structured hex-float text.
inline void buildHexFloatText(const HexFloatArgs& hf, int precision, HexFloatText& out) noexcept
{
    out = HexFloatText { };
    if (hf.mant == 0ULL) {
        out.trailZeros = precision > 0 ? precision : 0;
        return;
    }
    const char* hexd = hf.upper ? "0123456789ABCDEF" : "0123456789abcdef";
    int keepBits     = hf.mantBits;
    if ((precision >= 0) && (1 + 4 * precision < hf.mantBits))
        keepBits = 1 + 4 * precision;
    const uint64_t q    = roundHexMantissa(hf.mant, hf.mantBits, keepBits);
    const int leadShift = keepBits - 1;
    const int availFrac = (keepBits + 2) / 4;
    out.leadCh          = hexd[(q >> static_cast<unsigned int>(leadShift)) & 0xFU];
    const int emitAvail = ((precision >= 0) && (precision < availFrac)) ? precision : availFrac;
    for (int i = 1; (i <= emitAvail) && (out.sigFrac < static_cast<int>(sizeof(out.fracBuf))); ++i)
        out.fracBuf[out.sigFrac++] = hexd[extractHexNibble(q, leadShift, i)];
    adjustHexFracTail(precision, out);
    out.printedExp = hf.exp;
}

/// @brief Format a signed decimal exponent into reversed `expBuf` with at least `minDigits`.
/// @param expVal Signed exponent value.
/// @param minDigits Minimum digit count (`1` for `%a`, `2` for `%e`).
/// @param expSign Output `'+'` or `'-'`.
/// @param expBuf Output buffer of at least 16 bytes.
/// @return Number of digits written.
inline int formatExponentRev(int expVal, int minDigits, char& expSign, char* expBuf) noexcept
{
    expSign     = (expVal < 0) ? '-' : '+';
    uint32_t ae = (expVal < 0) ? (0U - static_cast<uint32_t>(expVal)) : static_cast<uint32_t>(expVal);
    int len     = 0;
    if (ae == 0U)
        expBuf[len++] = '0';
    while ((ae > 0U) && (len < 16)) {
        expBuf[len++] = static_cast<char>(static_cast<unsigned int>('0') + (ae % 10U));
        ae /= 10U;
    }
    while ((len < minDigits) && (len < 16))
        expBuf[len++] = '0';
    return len;
}

/// @brief Emit the `0x...p+/-exp` payload of a hexadecimal float.
/// @tparam EmitFn Callable taking `char`.
/// @param emit Character sink callback.
/// @param hf Normalised float payload.
/// @param txt Prepared hex-float text.
/// @param altForm True for `#` alternate form.
/// @param total Running emitted character counter.
template <typename EmitFn>
inline void emitHexFloatBody(
    EmitFn& emit, const HexFloatArgs& hf, const HexFloatText& txt, bool altForm, int& total) noexcept
{
    char expBuf[16] { };
    char expSign = '+';
    int expLen   = formatExponentRev(txt.printedExp, 1, expSign, expBuf);
    emitOne(emit, '0', total);
    emitOne(emit, hf.upper ? 'X' : 'x', total);
    emitOne(emit, txt.leadCh, total);
    if ((txt.sigFrac > 0) || (txt.trailZeros > 0) || altForm) {
        emitOne(emit, '.', total);
        for (int i = 0; i < txt.sigFrac; ++i)
            emitOne(emit, txt.fracBuf[i], total);
        emitPad(emit, '0', txt.trailZeros, total);
    }
    emitOne(emit, hf.upper ? 'P' : 'p', total);
    emitOne(emit, expSign, total);
    while (expLen > 0)
        emitOne(emit, expBuf[--expLen], total);
}

/// @brief Compute padding byte count for a formatted hexadecimal float.
/// @param txt Prepared hex-float text.
/// @param signCh Optional leading sign character.
/// @param sp Parsed format specification.
/// @return Non-negative clamped padding count.
inline int computeHexFloatPad(const HexFloatText& txt, char signCh, const PrintfSpec& sp) noexcept
{
    char expBuf[16] { };
    char expSign          = '+';
    const int expLen      = formatExponentRev(txt.printedExp, 1, expSign, expBuf);
    const bool hasDot     = ((txt.sigFrac > 0) || (txt.trailZeros > 0) || sp.altForm);
    const int64_t bodyLen = (signCh != '\0' ? 1LL : 0LL) + 3LL + (hasDot ? 1LL : 0LL)
        + static_cast<int64_t>(txt.sigFrac + txt.trailZeros + 2 + expLen);
    const int64_t padLen64
        = (static_cast<int64_t>(sp.width) > bodyLen) ? (static_cast<int64_t>(sp.width) - bodyLen) : 0LL;
    return padLen64 > kMaxPrintfCount ? kMaxPrintfCount : static_cast<int>(padLen64);
}

/// @brief Format a normalised mantissa as a hexadecimal float (`%a` style).
/// @tparam EmitFn Callable taking `char`.
/// @param emit Character sink callback.
/// @param hf Normalised mantissa, sign, and exponent.
/// @param sp Parsed format flags, width, and precision.
/// @param total Running emitted character counter.
template <typename EmitFn>
inline void emitHexFloat(EmitFn& emit, const HexFloatArgs& hf, const PrintfSpec& sp, int& total) noexcept
{
    const char signCh = selectSignChar(hf.negative, sp);
    HexFloatText txt { };
    buildHexFloatText(hf, sp.precision, txt);
    const int padLen = computeHexFloatPad(txt, signCh, sp);

    if (!sp.leftAlign && !sp.zeroPad)
        emitPad(emit, ' ', padLen, total);
    if (signCh != '\0')
        emitOne(emit, signCh, total);
    if (!sp.leftAlign && sp.zeroPad)
        emitPad(emit, '0', padLen, total);
    emitHexFloatBody(emit, hf, txt, sp.altForm, total);
    if (sp.leftAlign)
        emitPad(emit, ' ', padLen, total);
}

/// @brief Strip trailing fractional `'0'` digits and a trailing `'.'` from `body`.
/// @param body Formatted decimal buffer.
/// @param blen Current byte length; decremented in place.
inline void stripTrailingFracZeros(const char* body, int& blen) noexcept
{
    while ((blen > 0) && (body[blen - 1] == '0'))
        --blen;
    if ((blen > 0) && (body[blen - 1] == '.'))
        --blen;
}

/// @brief Render a finite non-negative `double` in scientific notation (`%e`/`%E`).
/// @param val Non-negative finite value.
/// @param opt Effective precision, case, and stripping options.
/// @param body Output buffer of at least 3400 bytes.
/// @return Number of bytes written to `body`.
inline int formatDoubleSci(double val, const DoubleBodyOpt& opt, char* body) noexcept
{
    const int e10 = ((__builtin_bit_cast(uint64_t, val) & 0x7FFFFFFFFFFFFFFFULL) == 0ULL) ? 0 : decExpOfDouble(val);
    BigInt scaled { };
    bigDoubleScaled(val, opt.prec - e10, scaled);
    char digs[3600];
    int nd = bigToDecStr(scaled, digs);
    if (nd == 0)
        digs[nd++] = '0';
    const int leadExp
        = ((__builtin_bit_cast(uint64_t, val) & 0x7FFFFFFFFFFFFFFFULL) == 0ULL) ? 0 : (e10 - opt.prec + nd - 1);
    int blen     = 0;
    body[blen++] = digs[0];
    if ((opt.prec > 0) || opt.altForm)
        body[blen++] = '.';
    for (int i = 1; i <= opt.prec; ++i)
        body[blen++] = (i < nd) ? digs[i] : '0';
    if (opt.stripZeros && (opt.prec > 0))
        stripTrailingFracZeros(body, blen);
    body[blen++] = opt.upper ? 'E' : 'e';
    char expSign = '+';
    char eb[16] { };
    int el       = formatExponentRev(leadExp, 2, expSign, eb);
    body[blen++] = expSign;
    while (el > 0)
        body[blen++] = eb[--el];
    return blen;
}

/// @brief Render a finite non-negative `double` in fixed-point notation (`%f`/`%F`).
/// @param val Non-negative finite value.
/// @param opt Effective precision, case, and stripping options.
/// @param body Output buffer of at least 3400 bytes.
/// @return Number of bytes written to `body`.
inline int formatDoubleFixed(double val, const DoubleBodyOpt& opt, char* body) noexcept
{
    BigInt scaled { };
    bigDoubleScaled(val, opt.prec, scaled);
    char digs[3600];
    const int nd = bigToDecStr(scaled, digs);
    int blen     = 0;
    if (nd <= opt.prec) {
        body[blen++] = '0';
        if ((opt.prec > 0) || opt.altForm) {
            body[blen++] = '.';
            for (int i = 0; i < opt.prec - nd; ++i)
                body[blen++] = '0';
            for (int i = 0; i < nd; ++i)
                body[blen++] = digs[i];
        }
    } else {
        for (int i = 0; i < nd - opt.prec; ++i)
            body[blen++] = digs[i];
        if ((opt.prec > 0) || opt.altForm) {
            body[blen++] = '.';
            for (int i = nd - opt.prec; i < nd; ++i)
                body[blen++] = digs[i];
        }
    }
    if (opt.stripZeros && (opt.prec > 0))
        stripTrailingFracZeros(body, blen);
    return blen;
}

/// @brief Resolve `%g`/`%G` scientific selection and effective precision.
/// @param val Non-negative finite value.
/// @param prec Input precision.
/// @param opt Output options updated with effective precision.
/// @return True when scientific notation applies.
inline bool resolveGeneralMode(double val, int prec, DoubleBodyOpt& opt) noexcept
{
    const int sig     = (prec == 0) ? 1 : prec;
    const int e10     = ((__builtin_bit_cast(uint64_t, val) & 0x7FFFFFFFFFFFFFFFULL) == 0ULL) ? 0 : decExpOfDouble(val);
    const bool useSci = ((e10 < -4) || (e10 >= sig));
    opt.prec          = useSci ? (sig - 1) : ((sig - 1 - e10 > 0) ? (sig - 1 - e10) : 0);
    return useSci;
}

/// @brief Render finite `val` into `body` selecting `%e` or `%f` for `%g`/`%G`.
/// @param val Non-negative finite value.
/// @param sp Parsed format specification.
/// @param body Output buffer of at least 3400 bytes.
/// @return Number of bytes written to `body`.
inline int formatDoubleFinite(double val, const PrintfSpec& sp, char* body) noexcept
{
    const int prec = (sp.precision < 0) ? 6 : (sp.precision > 3000 ? 3000 : sp.precision);
    DoubleBodyOpt opt { prec, (sp.spec == 'F') || (sp.spec == 'E') || (sp.spec == 'G'), sp.altForm, false };
    bool useSci = ((sp.spec == 'e') || (sp.spec == 'E'));
    if ((sp.spec == 'g') || (sp.spec == 'G')) {
        useSci         = resolveGeneralMode(val, prec, opt);
        opt.stripZeros = !sp.altForm;
    }
    return useSci ? formatDoubleSci(val, opt, body) : formatDoubleFixed(val, opt, body);
}

/// @brief Emit a signed, padded floating-point body buffer.
/// @tparam EmitFn Callable taking `char`.
/// @param emit Character sink callback.
/// @param signCh Optional leading sign character (`'\0'` for none).
/// @param body Rendered body bytes.
/// @param blen Length of `body`.
/// @param sp Parsed format specification (with effective `zeroPad`).
/// @param total Running emitted character counter.
struct DoubleSpan {
    /// @brief Optional sign prefix character.
    char signCh { '\0' };
    /// @brief Rendered body buffer.
    const char* body { nullptr };
    /// @brief Byte length of `body`.
    int blen { 0 };
    /// @brief Effective zero-pad flag.
    bool zeroPad { false };
};

/// @brief Emit a `DoubleSpan` with alignment and sign padding.
/// @tparam EmitFn Callable taking `char`.
/// @param emit Character sink callback.
/// @param span Rendered body and sign.
/// @param sp Parsed format specification.
/// @param total Running emitted character counter.
template <typename EmitFn>
inline void emitDoubleSpan(EmitFn& emit, const DoubleSpan& span, const PrintfSpec& sp, int& total) noexcept
{
    const int signLen = (span.signCh != '\0') ? 1 : 0;
    const int padLen  = (sp.width > (signLen + span.blen)) ? (sp.width - signLen - span.blen) : 0;
    if (!sp.leftAlign && !span.zeroPad)
        emitPad(emit, ' ', padLen, total);
    if (span.signCh != '\0')
        emitOne(emit, span.signCh, total);
    if (!sp.leftAlign && span.zeroPad)
        emitPad(emit, '0', padLen, total);
    for (int i = 0; i < span.blen; ++i)
        emitOne(emit, span.body[i], total);
    if (sp.leftAlign)
        emitPad(emit, ' ', padLen, total);
}

/// @brief Format a finite or special `IEEE-754` `double` into `emit`.
/// @tparam EmitFn Callable taking `char`.
/// @param emit Character sink callback.
/// @param val Floating-point value.
/// @param sp Parsed format specification.
/// @param total Running emitted character counter.
template <typename EmitFn> inline void emitDouble(EmitFn& emit, double val, const PrintfSpec& sp, int& total) noexcept
{
    const bool upper    = ((sp.spec == 'F') || (sp.spec == 'E') || (sp.spec == 'G'));
    const bool negative = __builtin_signbit(val) != 0;
    if (negative)
        val = -val;
    char body[3400] { };
    int blen     = 0;
    bool zeroPad = sp.zeroPad;
    if ((__builtin_isnan(val) != 0) || (__builtin_isinf(val) != 0)) {
        const char* s = (__builtin_isnan(val) != 0) ? (upper ? "NAN" : "nan") : (upper ? "INF" : "inf");
        for (int i = 0; i < 3; ++i)
            body[blen++] = s[i];
        zeroPad = false;
    } else {
        blen = formatDoubleFinite(val, sp, body);
    }
    emitDoubleSpan(emit, DoubleSpan { selectSignChar(negative, sp), body, blen, zeroPad }, sp, total);
}

/// @brief Parse an optional length modifier (`hh`, `h`, `l`, `ll`, `z`, `t`, `j`, `L`).
/// @tparam CharT Format string character type.
/// @param fmt Format cursor; advanced past the modifier.
/// @return Parsed `LengthMod`.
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
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - consumes variadic args via va_arg
template <typename CharT> inline bool parsePrintfSpec(const CharT*& fmt, PrintfSpec& sp, VarArgs& args) noexcept
{
    sp = PrintfSpec { };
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

/// @brief Store emitted character count for `%n` into a variadic pointer argument.
/// @param lenMod Parsed length modifier.
/// @param total Emitted character count.
/// @param args Active variadic argument list.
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
    case LengthMod::IntMax:
        *static_cast<uintmax_t*>(raw) = static_cast<uintmax_t>(total);
        break;
    default:
        *static_cast<int*>(raw) = total;
        break;
    }
}

/// @brief Decode and emit a multibyte `%s` string to a wide-character `emit` sink.
/// @tparam EmitFn Output wide sink callable.
/// @param emit Wide character sink callback.
/// @param sp Parsed format specification.
/// @param s Null-terminated narrow string (or null).
/// @param total Running emitted character counter.
template <typename EmitFn>
inline void emitPrintfMbToWide(EmitFn& emit, const PrintfSpec& sp, const char* s, int& total) noexcept
{
    if (s == nullptr)
        s = "(null)";
    wchar_t wbuf[512] { };
    size_t wlen = 0U;
    mbstate_t mb { };
    const char* cur = s;
    while ((*cur != '\0') && (wlen < 512U) && ((sp.precision < 0) || (wlen < static_cast<size_t>(sp.precision)))) {
        wchar_t wc     = 0;
        const size_t r = mbrtowc(&wc, cur, strLen(cur), &mb);
        if ((r == 0U) || (r == static_cast<size_t>(-1)) || (r == static_cast<size_t>(-2)))
            break;
        wbuf[wlen++] = wc;
        cur += r;
    }
    emitPaddedSlice(emit, wbuf, wlen, sp, total);
}

/// @brief Emit a wide `%ls` or narrow `%s` string to a wide-character `emit` sink.
/// @tparam EmitFn Output wide sink callable.
/// @param emit Wide character sink callback.
/// @param sp Parsed format specification.
/// @param args Active variadic argument list.
/// @param total Running emitted character counter.
template <typename EmitFn>
inline void emitPrintfWideString(EmitFn& emit, const PrintfSpec& sp, VarArgs& args, int& total) noexcept
{
    if (sp.lenMod == LengthMod::Long) {
        const wchar_t* ws = va_arg(args, const wchar_t*);
        if (ws == nullptr)
            ws = L"(null)";
        size_t wlen = 0U;
        while ((ws[wlen] != L'\0') && ((sp.precision < 0) || (wlen < static_cast<size_t>(sp.precision))))
            ++wlen;
        emitPaddedSlice(emit, ws, wlen, sp, total);
        return;
    }
    emitPrintfMbToWide(emit, sp, va_arg(args, const char*), total);
}

/// @brief Emit a narrow or wide `%s` string argument.
/// @tparam EmitFn Output sink callable.
/// @tparam CharT Output character type (`char` or `wchar_t`).
/// @param emit Character sink callback.
/// @param sp Parsed format specification.
/// @param args Active variadic argument list.
/// @param total Running emitted character counter.
template <typename EmitFn, typename CharT>
inline void emitPrintfString(EmitFn& emit, const PrintfSpec& sp, VarArgs& args, int& total) noexcept
{
    if constexpr (sizeof(CharT) > 1) {
        emitPrintfWideString(emit, sp, args, total);
    } else {
        const char* s = va_arg(args, const char*);
        if (s == nullptr)
            s = "(null)";
        const size_t slen = (sp.precision >= 0) ? strNlen(s, static_cast<size_t>(sp.precision)) : strLen(s);
        emitPaddedSlice(emit, s, slen, sp, total);
    }
}

/// @brief Pop and emit a signed integer (`%d`/`%i`) from `args`.
/// @tparam EmitFn Output sink callable.
/// @param emit Character sink callback.
/// @param sp Parsed format specification.
/// @param args Active variadic argument list.
/// @param total Running emitted character counter.
template <typename EmitFn>
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - consumes variadic args via va_arg
inline void emitPrintfSigned(EmitFn& emit, const PrintfSpec& sp, VarArgs& args, int& total) noexcept
{
    int64_t sval = 0LL;
    if ((sp.lenMod == LengthMod::Long) || (sp.lenMod == LengthMod::SizeT) || (sp.lenMod == LengthMod::PtrDiffT)
        || (sp.lenMod == LengthMod::IntMax)) {
        sval = static_cast<int64_t>(va_arg(args, long));
    } else if (sp.lenMod == LengthMod::LongLong) {
        sval = static_cast<int64_t>(va_arg(args, long long));
    } else {
        sval = static_cast<int64_t>(va_arg(args, int));
        if (sp.lenMod == LengthMod::Char)
            sval = static_cast<signed char>(sval);
        else if (sp.lenMod == LengthMod::Short)
            sval = static_cast<short>(sval);
    }
    const bool neg     = sval < 0LL;
    const uint64_t mag = neg ? (0ULL - static_cast<uint64_t>(sval)) : static_cast<uint64_t>(sval);
    PrintfSpec intSp   = sp;
    intSp.altForm      = false;
    emitInteger(emit, IntFormatArgs { mag, neg, 10U, false }, intSp, total);
}

/// @brief Pop and emit an unsigned integer (`%u`/`%o`/`%x`/`%X`) from `args`.
/// @tparam EmitFn Output sink callable.
/// @param emit Character sink callback.
/// @param sp Parsed format specification.
/// @param args Active variadic argument list.
/// @param total Running emitted character counter.
template <typename EmitFn>
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - consumes variadic args via va_arg
inline void emitPrintfUnsigned(EmitFn& emit, const PrintfSpec& sp, VarArgs& args, int& total) noexcept
{
    uint64_t uval = 0ULL;
    if ((sp.lenMod == LengthMod::Long) || (sp.lenMod == LengthMod::SizeT) || (sp.lenMod == LengthMod::PtrDiffT)
        || (sp.lenMod == LengthMod::IntMax)) {
        uval = static_cast<uint64_t>(va_arg(args, unsigned long));
    } else if (sp.lenMod == LengthMod::LongLong) {
        uval = static_cast<uint64_t>(va_arg(args, unsigned long long));
    } else {
        uval = static_cast<uint64_t>(va_arg(args, unsigned int));
        if (sp.lenMod == LengthMod::Char)
            uval &= 0xFFULL;
        else if (sp.lenMod == LengthMod::Short)
            uval &= 0xFFFFULL;
    }
    const unsigned int base = (sp.spec == 'o') ? 8U : (((sp.spec == 'x') || (sp.spec == 'X')) ? 16U : 10U);
    PrintfSpec intSp        = sp;
    intSp.plusSign          = false;
    intSp.spaceSign         = false;
    emitInteger(emit, IntFormatArgs { uval, false, base, sp.spec == 'X' }, intSp, total);
}

/// @brief Emit a `long double` `%La`/`%LA` argument.
/// @tparam EmitFn Output sink callable.
/// @param emit Character sink callback.
/// @param sp Parsed format specification.
/// @param ld Input `long double` value.
/// @param total Running emitted character counter.
template <typename EmitFn>
inline void emitPrintfLongDoubleHex(EmitFn& emit, const PrintfSpec& sp, long double ld, int& total) noexcept
{
    struct LdRepr {
        uint64_t m;
        uint16_t se;
        uint16_t pad[3];
    } repr { };
    __builtin_memcpy(&repr, &ld, sizeof(repr));
    const bool neg    = (repr.se & 0x8000U) != 0U;
    const int be      = static_cast<int>(repr.se & 0x7FFFU);
    const bool msbSet = (repr.m & (1ULL << 63U)) != 0ULL;
    const bool upperA = (sp.spec == 'A');
    if ((be == 0x7FFF) || ((be > 0) && !msbSet)) {
        const bool isInf  = ((be == 0x7FFF) && (repr.m == (1ULL << 63U)));
        const char* str   = isInf ? (upperA ? "INF" : "inf") : (upperA ? "NAN" : "nan");
        const char signCh = selectSignChar(neg, sp);
        char buf[4] { };
        // else: intentionally unhandled
        size_t len = 0U;
        if (signCh != '\0')
            buf[len++] = signCh;
        for (int i = 0; i < 3; ++i)
            buf[len++] = str[i];
        emitPaddedSlice(emit, buf, len, sp, total);
        return;
    }
    const int e = (be == 0) ? -16382 : (be - 16383);
    emitHexFloat(emit, HexFloatArgs { neg, repr.m, 64, e, upperA }, sp, total);
}

/// @brief Pop and emit a `%a`/`%A` floating-point argument.
/// @tparam EmitFn Output sink callable.
/// @param emit Character sink callback.
/// @param sp Parsed format specification.
/// @param args Active variadic argument list.
/// @param total Running emitted character counter.
template <typename EmitFn>
inline void emitPrintfHexFloat(EmitFn& emit, const PrintfSpec& sp, VarArgs& args, int& total) noexcept
{
    if (sp.lenMod == LengthMod::LongDouble) {
        emitPrintfLongDoubleHex(emit, sp, va_arg(args, long double), total);
        return;
    }
    const double dval = va_arg(args, double);
    uint64_t bits     = 0ULL;
    __builtin_memcpy(&bits, &dval, sizeof(bits));
    const bool neg = (bits >> 63U) != 0ULL;
    const int be   = static_cast<int>((bits >> 52U) & 0x7FFULL);
    uint64_t m     = bits & 0xFFFFFFFFFFFFFULL;
    const int e    = (be == 0) ? -1022 : (be - 1023);
    if (be != 0)
        m |= (1ULL << 52U);
    emitHexFloat(emit, HexFloatArgs { neg, m, 53, e, sp.spec == 'A' }, sp, total);
}

/// @brief Test whether `spec` is an unsigned integer specifier (`u`, `o`, `x`, `X`).
/// @param spec Conversion character.
/// @return True for unsigned integer specifiers.
constexpr bool isUnsignedSpec(char spec) noexcept
{
    return (spec == 'u') || (spec == 'o') || (spec == 'x') || (spec == 'X');
}

/// @brief Test whether `spec` is a decimal floating-point specifier (`f`, `F`, `e`, `E`, `g`, `G`).
/// @param spec Conversion character.
/// @return True for decimal float specifiers.
constexpr bool isDecFloatSpec(char spec) noexcept
{
    return (spec == 'f') || (spec == 'F') || (spec == 'e') || (spec == 'E') || (spec == 'g') || (spec == 'G');
}

/// @brief Dispatch numeric `printf` specifiers (`p`, `d`, `i`, `u`, `o`, `x`, `X`, `a`, `A`, `f`, `e`, `g`).
/// @tparam EmitFn Output sink callable.
/// @param emit Character sink callback.
/// @param sp Parsed format specification.
/// @param args Active variadic argument list.
/// @param total Running emitted character counter.
/// @return True when `sp.spec` was handled.
template <typename EmitFn>
inline bool emitPrintfNumeric(EmitFn& emit, const PrintfSpec& sp, VarArgs& args, int& total) noexcept
{
    if (sp.spec == 'p') {
        const uintptr_t ptrVal = __builtin_bit_cast(uintptr_t, va_arg(args, void*));
        if (ptrVal == 0U) {
            emitPaddedSlice(emit, "(nil)", 5U, sp, total);
        } else {
            PrintfSpec pSp = sp;
            pSp.plusSign   = false;
            pSp.spaceSign  = false;
            pSp.altForm    = true;
            emitInteger(emit, IntFormatArgs { static_cast<uint64_t>(ptrVal), false, 16U, false }, pSp, total);
        }
        return true;
    }
    if ((sp.spec == 'd') || (sp.spec == 'i')) {
        emitPrintfSigned(emit, sp, args, total);
        return true;
    }
    if (isUnsignedSpec(sp.spec)) {
        emitPrintfUnsigned(emit, sp, args, total);
        return true;
    }
    if ((sp.spec == 'a') || (sp.spec == 'A')) {
        emitPrintfHexFloat(emit, sp, args, total);
        return true;
    }
    if (isDecFloatSpec(sp.spec)) {
        const double dval = (sp.lenMod == LengthMod::LongDouble) ? static_cast<double>(va_arg(args, long double))
                                                                 : va_arg(args, double);
        emitDouble(emit, dval, sp, total);
        return true;
    }
    return false;
}

/// @brief Dispatch one parsed `printf` conversion specifier.
/// @tparam EmitFn Output sink callable.
/// @tparam CharT Output character type.
/// @param emit Character sink callback.
/// @param sp Parsed format specification.
/// @param args Active variadic argument list.
/// @param total Running emitted character counter.
template <typename EmitFn, typename CharT>
inline void emitPrintfConversion(EmitFn& emit, const PrintfSpec& sp, VarArgs& args, int& total) noexcept
{
    if (sp.spec == '%') {
        emitOne(emit, static_cast<CharT>('%'), total);
        return;
    }
    if (sp.spec == 'c') {
        const CharT ch = ((sizeof(CharT) > 1) && (sp.lenMod == LengthMod::Long))
            ? static_cast<CharT>(va_arg(args, wint_t))
            : static_cast<CharT>(va_arg(args, int));
        emitPaddedSlice(emit, &ch, 1U, sp, total);
        return;
    }
    if (sp.spec == 's') {
        emitPrintfString<EmitFn, CharT>(emit, sp, args, total);
        return;
    }
    if (sp.spec == 'n') {
        storePrintfCount(sp.lenMod, total, args);
        return;
    }
    if (emitPrintfNumeric(emit, sp, args, total))
        return;
    emitOne(emit, static_cast<CharT>('%'), total);
    emitOne(emit, static_cast<CharT>(sp.spec), total);
}

/// @brief Store a signed integer into a destination pointer selected by `lenMod`.
/// @param dst Pointer argument popped from variadic args.
/// @param lenMod Parsed length modifier.
/// @param val Signed 64-bit parsed value.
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

/// @brief Stateful reader driving `parseScanf` conversions.
/// @tparam Io `ScanfIo` callback bundle type.
template <typename Io> class ScanfEngine {
public:
    /// @brief Construct a `ScanfEngine` over `io`.
    /// @param io Input and heap callback bundle.
    explicit ScanfEngine(Io& io) noexcept
        : io_(io)
    {
    }

    /// @brief Return count of assigned conversions so far.
    /// @return Assigned item count.
    int assigned() const noexcept
    {
        return assigned_;
    }

    /// @brief Execute `scanf` format string `fmt` into `args`.
    /// @param fmt Null-terminated format string.
    /// @param args Active variadic destination list.
    /// @return Assigned count or `-1` on early input failure.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int run(const char* fmt, VarArgs& args) noexcept
    {
        while (*fmt != '\0') {
            if ((isSpace(static_cast<uint8_t>(*fmt)) != 0)) {
                while ((isSpace(static_cast<uint8_t>(*fmt)) != 0))
                    ++fmt;
                skipInputSpace();
                continue;
            }
            if (*fmt != '%') {
                const ScanfStatus st = matchLiteral(*fmt++);
                if (st != ScanfStatus::Continue)
                    return finishStatus(st);
                continue;
            }
            ++fmt;
            if (*fmt == '%') {
                ++fmt;
                const ScanfStatus st = matchLiteral('%');
                if (st != ScanfStatus::Continue)
                    return finishStatus(st);
                continue;
            }
            ScanfSpec sp { };
            if (!parseScanfSpec(fmt, sp))
                break;
            const ScanfStatus st = dispatchSpec(fmt, sp, args);
            if (st != ScanfStatus::Continue)
                return finishStatus(st);
        }
        return assigned_;
    }

private:
    /// @brief Mutable destination state for `%s` and `%[...]` scanning.
    struct StringSink {
        /// @brief Caller buffer for non-`%m` output.
        char* dst { nullptr };
        /// @brief Caller pointer slot for `%m` output.
        char** mDst { nullptr };
        /// @brief Heap buffer for `%m` output.
        char* dynBuf { nullptr };
        /// @brief Allocated capacity of `dynBuf`.
        size_t cap { 32U };
        /// @brief Bytes written so far.
        size_t len { 0U };
    };

    /// @brief Read one byte and increment `consumed_`.
    /// @return Byte value `0..255`, or `-1` on EOF.
    int nextCh() noexcept
    {
        const int c = io_.getc();
        if (c >= 0)
            ++consumed_;
        return c;
    }

    /// @brief Push back one byte and decrement `consumed_`.
    /// @param c Byte value, or `-1` (no-op).
    void pushCh(int c) noexcept
    {
        if (c >= 0) {
            io_.ungetc(c);
            if (consumed_ > 0U)
                --consumed_;
        }
    }

    /// @brief Skip consecutive whitespace bytes from the input stream.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    void skipInputSpace() noexcept
    {
        int c = nextCh();
        while ((c >= 0) && (isSpace(c) != 0))
            c = nextCh();
        pushCh(c);
    }

    /// @brief Convert a terminal `ScanfStatus` into the POSIX `scanf` return value.
    /// @param st Terminal status.
    /// @return Assigned item count or `-1`.
    int finishStatus(ScanfStatus st) const noexcept
    {
        return ((st == ScanfStatus::StopEof) && (assigned_ == 0)) ? -1 : assigned_;
    }

    /// @brief Match a single literal byte `expected` from the input stream.
    /// @param expected Expected character.
    /// @return `Continue`, `StopMatch`, or `StopEof`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    ScanfStatus matchLiteral(char expected) noexcept
    {
        const int c = nextCh();
        if (c < 0)
            return ScanfStatus::StopEof;
        if (c != static_cast<uint8_t>(expected)) {
            pushCh(c);
            return ScanfStatus::StopMatch;
        }
        return ScanfStatus::Continue;
    }

    /// @brief Append one character into `sink`, growing `dynBuf` when needed.
    /// @param sink Active string sink.
    /// @param ch Byte to append.
    /// @return True on success, or false on allocation failure.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool appendSinkChar(StringSink& sink, char ch) noexcept
    {
        if (sink.dst != nullptr) {
            sink.dst[sink.len++] = ch;
            return true;
        }
        if ((sink.mDst == nullptr) || (sink.dynBuf == nullptr)) {
            ++sink.len;
            return true;
        }
        if (sink.len + 2U >= sink.cap) {
            if (sink.cap > (static_cast<size_t>(-1) / 2U))
                return false;
            const size_t nextCap = sink.cap * 2U;
            auto* grown          = static_cast<char*>(io_.alloc(nextCap));
            if (grown == nullptr)
                return false;
            (void)memCpy(grown, sink.dynBuf, sink.len);
            io_.freeFn(sink.dynBuf);
            sink.dynBuf = grown;
            sink.cap    = nextCap;
        }
        sink.dynBuf[sink.len++] = ch;
        return true;
    }

    /// @brief Initialise `sink` from `sp` and `args`.
    /// @param sp Parsed specification.
    /// @param args Active variadic argument list.
    /// @param sink Output sink state.
    /// @param initCap Initial `%m` heap capacity in bytes.
    /// @return False on `%m` allocation failure.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - consumes variadic args via va_arg
    bool initSink(const ScanfSpec& sp, VarArgs& args, StringSink& sink, size_t initCap = 32U) const noexcept
    {
        sink     = StringSink { };
        sink.cap = initCap;
        if (!sp.suppress && !sp.allocateBuf)
            sink.dst = va_arg(args, char*);
        else if (!sp.suppress && sp.allocateBuf)
            sink.mDst = va_arg(args, char**);
        if (sink.mDst != nullptr) {
            sink.dynBuf = static_cast<char*>(io_.alloc(sink.cap));
            if (sink.dynBuf == nullptr)
                return false;
        }
        // else: intentionally unhandled
        return true;
    }

    /// @brief Finalise `sink` after scanning `%s` or `%[...]`.
    /// @param sink Active string sink.
    /// @param sp Parsed specification.
    /// @param allocFailed True when dynamic growth failed.
    /// @param eofHit True when EOF terminated scanning with zero bytes.
    /// @return Resulting `ScanfStatus`.
    ScanfStatus finishSink(StringSink& sink, const ScanfSpec& sp, bool allocFailed, bool eofHit) noexcept
    {
        if (allocFailed) {
            if (sink.dynBuf != nullptr)
                io_.freeFn(sink.dynBuf);
            return ScanfStatus::StopEof;
        }
        if (sink.len == 0U) {
            if (sink.dynBuf != nullptr)
                io_.freeFn(sink.dynBuf);
            return eofHit ? ScanfStatus::StopEof : ScanfStatus::StopMatch;
        }
        if (sink.dst != nullptr)
            sink.dst[sink.len] = '\0';
        if (sink.mDst != nullptr) {
            sink.dynBuf[sink.len] = '\0';
            *sink.mDst            = sink.dynBuf;
        }
        if (!sp.suppress)
            ++assigned_;
        return ScanfStatus::Continue;
    }

    /// @brief Read `count` raw characters into optional `outBuf`.
    /// @param outBuf Destination buffer, or `nullptr` when suppressed.
    /// @param count Number of bytes required.
    /// @return True when all `count` bytes were read before EOF.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool readExactChars(char* outBuf, size_t count) noexcept
    {
        for (size_t got = 0U; got < count; ++got) {
            const int c = nextCh();
            if (c < 0)
                return false;
            if (outBuf != nullptr)
                outBuf[got] = static_cast<char>(c);
        }
        return true;
    }

    /// @brief Execute `%c` conversion.
    /// @param sp Parsed specification.
    /// @param args Active variadic argument list.
    /// @return Resulting `ScanfStatus`.
    ScanfStatus scanChar(const ScanfSpec& sp, VarArgs& args) noexcept
    {
        const size_t count = (sp.width == 0U) ? 1U : sp.width;
        StringSink sink { };
        if (!initSink(sp, args, sink, count))
            return ScanfStatus::StopEof;
        if (!readExactChars(sink.dst != nullptr ? sink.dst : sink.dynBuf, count)) {
            if (sink.dynBuf != nullptr)
                io_.freeFn(sink.dynBuf);
            return ScanfStatus::StopEof;
        }
        if (sink.mDst != nullptr)
            *sink.mDst = sink.dynBuf;
        if (!sp.suppress)
            ++assigned_;
        return ScanfStatus::Continue;
    }

    /// @brief Execute `%[...]` conversion.
    /// @param fmt Format cursor positioned after `[`; advanced past `]`.
    /// @param sp Parsed specification.
    /// @param args Active variadic argument list.
    /// @return Resulting `ScanfStatus`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    ScanfStatus scanBracket(const char*& fmt, const ScanfSpec& sp, VarArgs& args) noexcept
    {
        bool invert = false;
        bool map[256] { };
        parseScanfScanset(fmt, map, invert);
        StringSink sink { };
        if (!initSink(sp, args, sink))
            return ScanfStatus::StopEof;
        const size_t maxRead = (sp.width == 0U) ? static_cast<size_t>(-1) : sp.width;
        bool eofHit          = false;
        bool allocFailed     = false;
        while (sink.len < maxRead) {
            const int c = nextCh();
            if (c < 0) {
                eofHit = true;
                break;
            }
            if ((map[static_cast<uint8_t>(c)] != invert) == false) {
                pushCh(c);
                break;
            }
            if (!appendSinkChar(sink, static_cast<char>(c))) {
                allocFailed = true;
                break;
            }
        }
        return finishSink(sink, sp, allocFailed, eofHit);
    }

    /// @brief Execute `%s` conversion after skipping leading whitespace.
    /// @param sp Parsed specification.
    /// @param args Active variadic argument list.
    /// @return Resulting `ScanfStatus`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    ScanfStatus scanString(const ScanfSpec& sp, VarArgs& args) noexcept
    {
        StringSink sink { };
        if (!initSink(sp, args, sink))
            return ScanfStatus::StopEof;
        const size_t maxRead = (sp.width == 0U) ? static_cast<size_t>(-1) : sp.width;
        bool allocFailed     = false;
        while (sink.len < maxRead) {
            const int c = nextCh();
            if ((c < 0) || (isSpace(c) != 0)) {
                pushCh(c);
                break;
            }
            if (!appendSinkChar(sink, static_cast<char>(c))) {
                allocFailed = true;
                break;
            }
        }
        return finishSink(sink, sp, allocFailed, false);
    }

    /// @brief Resolve initial numeric base for a `scanf` integer specifier.
    /// @param spec Conversion specifier character.
    /// @return Initial base (`0`, `8`, `10`, or `16`).
    static constexpr int scanfIntBase(char spec) noexcept
    {
        if (spec == 'o')
            return 8;
        if ((spec == 'x') || (spec == 'X') || (spec == 'p'))
            return 16;
        return spec == 'i' ? 0 : 10;
    }

    /// @brief Read optional `0` / `0x` radix prefix for `readIntToken`.
    /// @param tok Token buffer.
    /// @param maxTok Maximum token length.
    /// @param tlen Active token length.
    /// @param c Current lookahead byte.
    /// @param base Input/output numeric base.
    /// @return True when `"0x"` was consumed without trailing hex digits yet.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool readIntRadixPrefix(char* tok, size_t maxTok, size_t& tlen, int& c, int& base) noexcept
    {
        if ((base != 0) && (base != 16))
            return false;
        if ((tlen >= maxTok) || (c != '0')) {
            if (base == 0)
                base = 10;
            return false;
        }
        tok[tlen++] = '0';
        c           = nextCh();
        if ((tlen < maxTok) && ((c == 'x') || (c == 'X'))) {
            tok[tlen++] = static_cast<char>(c);
            c           = nextCh();
            base        = 16;
            return true;
        }
        if (base == 0)
            base = 8;
        return false;
    }

    /// @brief Validate that a collected integer token has at least one digit.
    /// @param tok Null-terminated token buffer.
    /// @param tlen Byte length of `tok`.
    /// @param hexPrefixOnly True when `"0x"` had no following hex digits.
    /// @return True when `tok` is valid.
    static constexpr bool isValidIntTok(const char* tok, size_t tlen, bool hexPrefixOnly) noexcept
    {
        if (hexPrefixOnly || (tlen == 0U))
            return false;
        return !((tlen == 1U) && ((tok[0] == '+') || (tok[0] == '-')));
    }

    /// @brief Read an integer token for `%d`/`%i`/`%u`/`%o`/`%x`/`%X`/`%p`.
    /// @param sp Parsed specification.
    /// @param tok Output null-terminated token buffer (`128` bytes).
    /// @param outBase Output resolved numeric base.
    /// @return True when a valid integer token was read.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool readIntToken(const ScanfSpec& sp, char tok[128], int& outBase) noexcept
    {
        const size_t maxTok = ((sp.width == 0U) || (sp.width >= 128U)) ? 127U : sp.width;
        size_t tlen         = 0U;
        int c               = nextCh();
        if ((tlen < maxTok) && ((c == '+') || (c == '-'))) {
            tok[tlen++] = static_cast<char>(c);
            c           = nextCh();
        }
        outBase            = scanfIntBase(sp.spec);
        bool hexPrefixOnly = readIntRadixPrefix(tok, maxTok, tlen, c, outBase);
        while ((tlen < maxTok) && (c >= 0) && (digitValue(static_cast<char>(c), outBase) >= 0)) {
            tok[tlen++]   = static_cast<char>(c);
            c             = nextCh();
            hexPrefixOnly = false;
        }
        pushCh(c);
        tok[tlen] = '\0';
        return isValidIntTok(tok, tlen, hexPrefixOnly);
    }

    /// @brief Execute integer or pointer (`%d`/`%i`/`%u`/`%o`/`%x`/`%X`/`%p`) conversion.
    /// @param sp Parsed specification.
    /// @param args Active variadic argument list.
    /// @return Resulting `ScanfStatus`.
    ScanfStatus scanInteger(const ScanfSpec& sp, VarArgs& args) noexcept
    {
        char tok[128] { };
        int base = 10;
        if (!readIntToken(sp, tok, base))
            return ScanfStatus::StopMatch;
        char* endp   = nullptr;
        int dummyErr = 0;
        if ((sp.spec == 'd') || (sp.spec == 'i')) {
            const int64_t v = strToLL(tok, &endp, base, dummyErr);
            if ((endp == tok) || (*endp != '\0'))
                return ScanfStatus::StopMatch;
            if (!sp.suppress) {
                storeSignedScanf(va_arg(args, void*), sp.lenMod, v);
                ++assigned_;
            }
            return ScanfStatus::Continue;
        }
        const uint64_t v = strToULL(tok, &endp, base, dummyErr);
        if (endp == tok)
            return ScanfStatus::StopMatch;
        if (!sp.suppress) {
            if (sp.spec == 'p')
                *va_arg(args, void**) = __builtin_bit_cast(void*, static_cast<uintptr_t>(v));
            else
                storeUnsignedScanf(va_arg(args, void*), sp.lenMod, v);
            ++assigned_;
        }
        return ScanfStatus::Continue;
    }

    /// @brief Read optional `(...)` payload following `nan`.
    /// @param tok Token buffer.
    /// @param tlen Active token length.
    /// @param maxTok Maximum token length.
    /// @param c Current lookahead byte.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    void readNanPayload(char* tok, size_t& tlen, size_t maxTok, int& c) noexcept
    {
        if ((c != '(') || (tlen >= maxTok))
            return;
        tok[tlen++] = '(';
        c           = nextCh();
        while ((tlen < maxTok) && (c >= 0) && ((isAlnum(c) != 0) || (c == '_'))) {
            tok[tlen++] = static_cast<char>(c);
            c           = nextCh();
        }
        if ((c == ')') && (tlen < maxTok)) {
            tok[tlen++] = ')';
            c           = nextCh();
        }
    }

    /// @brief Read `inf`, `infinity`, or `nan(...)` float token into `tok`.
    /// @param tok Token buffer.
    /// @param tlen Active token length.
    /// @param maxTok Maximum token length.
    /// @param c Current lookahead byte; updated past consumed bytes.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    void readSpecialFloatTok(char* tok, size_t& tlen, size_t maxTok, int& c) noexcept
    {
        const bool isInfStart = ((c == 'i') || (c == 'I'));
        const char* word      = isInfStart ? "infinity" : "nan";
        for (size_t i = 0U; (word[i] != '\0') && (tlen < maxTok); ++i) {
            const char uc = static_cast<char>(word[i] - 'a' + 'A');
            if ((c != word[i]) && (c != uc))
                break;
            tok[tlen++] = static_cast<char>(c);
            c           = nextCh();
        }
        if (!isInfStart && (tlen >= 3U))
            readNanPayload(tok, tlen, maxTok, c);
    }

    /// @brief Read optional signed decimal exponent (`e`/`E` or `p`/`P`) into `tok`.
    /// @param tok Token buffer.
    /// @param tlen Active token length.
    /// @param maxTok Maximum token length.
    /// @param c Current lookahead byte; updated past consumed bytes.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    void readFloatExpTok(char* tok, size_t& tlen, size_t maxTok, int& c) noexcept
    {
        tok[tlen++] = static_cast<char>(c);
        c           = nextCh();
        if ((tlen < maxTok) && ((c == '+') || (c == '-'))) {
            tok[tlen++] = static_cast<char>(c);
            c           = nextCh();
        }
        while ((tlen < maxTok) && (c >= 0) && (isDigit(c) != 0)) {
            tok[tlen++] = static_cast<char>(c);
            c           = nextCh();
        }
    }

    /// @brief Read consecutive digits matching `pred` into `tok`.
    /// @tparam PredFn Predicate taking `int`.
    /// @param tok Token buffer.
    /// @param tlen Active token length.
    /// @param maxTok Maximum token length.
    /// @param c Current lookahead byte.
    /// @param pred Character classification predicate.
    /// @return Number of digits consumed.
    template <typename PredFn>
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    size_t readFloatDigits(char* tok, size_t& tlen, size_t maxTok, int& c, PredFn pred) noexcept
    {
        size_t count = 0U;
        while ((tlen < maxTok) && (c >= 0) && pred(c)) {
            tok[tlen++] = static_cast<char>(c);
            c           = nextCh();
            ++count;
        }
        return count;
    }

    /// @brief Read hexadecimal floating-point digits and optional `p` exponent into `tok`.
    /// @param tok Token buffer.
    /// @param tlen Active token length.
    /// @param maxTok Maximum token length.
    /// @param c Current lookahead byte positioned at `'x'`/`'X'`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    void readHexFloatTok(char* tok, size_t& tlen, size_t maxTok, int& c) noexcept
    {
        tok[tlen++]      = static_cast<char>(c);
        c                = nextCh();
        size_t hexDigits = readFloatDigits(tok, tlen, maxTok, c, [](int ch) noexcept { return isXdigit(ch); });
        if ((tlen < maxTok) && (c == '.')) {
            tok[tlen++] = '.';
            c           = nextCh();
            hexDigits += readFloatDigits(tok, tlen, maxTok, c, [](int ch) noexcept { return isXdigit(ch); });
        }
        if ((hexDigits != 0U) && (tlen < maxTok) && ((c == 'p') || (c == 'P')))
            readFloatExpTok(tok, tlen, maxTok, c);
    }

    /// @brief Read decimal floating-point digits and optional `e` exponent into `tok`.
    /// @param tok Token buffer.
    /// @param tlen Active token length.
    /// @param maxTok Maximum token length.
    /// @param c Current lookahead byte.
    /// @return True when at least one digit was present.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool readDecFloatTok(char* tok, size_t& tlen, size_t maxTok, int& c) noexcept
    {
        size_t digits = ((tlen > 0U) && (tok[tlen - 1U] == '0')) ? 1U : 0U;
        digits += readFloatDigits(tok, tlen, maxTok, c, [](int ch) noexcept { return isDigit(ch); });
        if ((tlen < maxTok) && (c == '.')) {
            tok[tlen++] = '.';
            c           = nextCh();
            digits += readFloatDigits(tok, tlen, maxTok, c, [](int ch) noexcept { return isDigit(ch); });
        }
        if (digits == 0U)
            return false;
        if ((tlen < maxTok) && ((c == 'e') || (c == 'E')))
            readFloatExpTok(tok, tlen, maxTok, c);
        return true;
    }

    /// @brief Test whether `c` can start an `inf`/`nan` floating-point token.
    /// @param c Candidate character.
    /// @return True for `i`, `I`, `n`, or `N`.
    static constexpr bool isSpecialFloatStart(int c) noexcept
    {
        return (c == 'i') || (c == 'I') || (c == 'n') || (c == 'N');
    }

    /// @brief Read a floating-point token (special, hex, or decimal) into `tok`.
    /// @param maxTok Maximum token length.
    /// @param tok Output null-terminated token buffer.
    /// @param tlen Output token length.
    /// @return True when a syntactically valid float token was collected.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool readFloatToken(size_t maxTok, char* tok, size_t& tlen) noexcept
    {
        tlen  = 0U;
        int c = nextCh();
        if ((tlen < maxTok) && ((c == '+') || (c == '-'))) {
            tok[tlen++] = static_cast<char>(c);
            c           = nextCh();
        }
        bool ok = true;
        if ((tlen < maxTok) && isSpecialFloatStart(c)) {
            readSpecialFloatTok(tok, tlen, maxTok, c);
        } else if ((tlen < maxTok) && (c == '0')) {
            tok[tlen++] = '0';
            c           = nextCh();
            if ((tlen < maxTok) && ((c == 'x') || (c == 'X')))
                readHexFloatTok(tok, tlen, maxTok, c);
            else
                ok = readDecFloatTok(tok, tlen, maxTok, c);
        } else {
            ok = readDecFloatTok(tok, tlen, maxTok, c);
        }
        pushCh(c);
        tok[tlen] = '\0';
        return ok;
    }

    /// @brief Execute floating-point (`%f`/`%e`/`%g`) conversion.
    /// @param sp Parsed specification.
    /// @param args Active variadic argument list.
    /// @return Resulting `ScanfStatus`.
    ScanfStatus scanFloat(const ScanfSpec& sp, VarArgs& args) noexcept
    {
        char tok[512] { };
        const size_t maxTok = ((sp.width == 0U) || (sp.width >= sizeof(tok))) ? (sizeof(tok) - 1U) : sp.width;
        size_t tlen         = 0U;
        if (!readFloatToken(maxTok, tok, tlen))
            return ScanfStatus::StopMatch;
        char* endp     = nullptr;
        int dummyErr   = 0;
        const double d = strToDouble(tok, &endp, dummyErr);
        if (endp != tok + tlen)
            return ScanfStatus::StopMatch;
        if (!sp.suppress) {
            if (sp.lenMod == LengthMod::LongDouble)
                *va_arg(args, long double*) = static_cast<long double>(d);
            else if (sp.lenMod == LengthMod::Long)
                *va_arg(args, double*) = d;
            else
                *va_arg(args, float*) = static_cast<float>(d);
            ++assigned_;
        }
        return ScanfStatus::Continue;
    }

    /// @brief Test whether `spec` is an integer or pointer `scanf` specifier.
    /// @param spec Conversion character.
    /// @return True for `d`, `i`, `u`, `o`, `x`, `X`, or `p`.
    static constexpr bool isScanfIntSpec(char spec) noexcept
    {
        return (spec == 'd') || (spec == 'i') || isUnsignedSpec(spec) || (spec == 'p');
    }

    /// @brief Dispatch one parsed `scanf` conversion specifier.
    /// @param fmt Format cursor (advanced for `%[...]`).
    /// @param sp Parsed specification.
    /// @param args Active variadic argument list.
    /// @return Resulting `ScanfStatus`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    ScanfStatus dispatchSpec(const char*& fmt, const ScanfSpec& sp, VarArgs& args) noexcept
    {
        if (sp.spec == 'n') {
            if (!sp.suppress)
                storePrintfCount(sp.lenMod, static_cast<int>(consumed_), args);
            return ScanfStatus::Continue;
        }
        if (sp.spec == 'c')
            return scanChar(sp, args);
        if (sp.spec == '[')
            return scanBracket(fmt, sp, args);

        skipInputSpace();
        const int peek = nextCh();
        if (peek < 0)
            return ScanfStatus::StopEof;
        pushCh(peek);

        if (sp.spec == 's')
            return scanString(sp, args);
        if (isScanfIntSpec(sp.spec))
            return scanInteger(sp, args);
        if (isDecFloatSpec(sp.spec))
            return scanFloat(sp, args);
        return ScanfStatus::StopMatch;
    }

    /// @brief Underlying stream and heap callback bundle.
    Io& io_;
    /// @brief Count of input bytes consumed so far.
    size_t consumed_ { 0U };
    /// @brief Count of successfully assigned conversions.
    int assigned_ { 0 };
};

} // namespace detail

/// @brief Format `fmt` with `ap` and write characters through `emit`.
/// @tparam EmitFn Callable accepting one character.
/// @tparam CharT Format string character type (`char` or `wchar_t`).
/// @param emit Output character callback.
/// @param fmt Null-terminated `printf` format string.
/// @param ap Variadic argument list.
/// @return Total number of characters emitted.
template <typename EmitFn, typename CharT>
inline int formatPrintfImpl(EmitFn&& emit, const CharT* fmt, VarArgs ap) noexcept
{
    if (fmt == nullptr)
        return -1;
    VarArgs args;
    va_copy(args, ap); // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C ABI
    int total = 0;
    while (*fmt != '\0') {
        if (*fmt != '%') {
            detail::emitOne(emit, *fmt++, total);
            continue;
        }
        ++fmt;
        detail::PrintfSpec sp { };
        if (!detail::parsePrintfSpec(fmt, sp, args))
            break;
        detail::emitPrintfConversion<EmitFn, CharT>(emit, sp, args, total);
    }
    va_end(args);
    return total;
}

/// @brief Wide-character implementation of the formatting engine.
/// @tparam EmitFn Callable taking `wchar_t`.
/// @param emit Output wide character callback.
/// @param fmt Null-terminated wide format string.
/// @param ap Variadic argument list.
/// @return Total number of wide characters emitted.
template <typename EmitFn> inline int formatWPrintfImpl(EmitFn& emit, const wchar_t* fmt, VarArgs ap) noexcept
{
    return formatPrintfImpl<EmitFn&, wchar_t>(emit, fmt, ap);
}

/// @brief Format `ap` into narrow characters using `emit`, per `printf` rules.
/// @tparam EmitFn Callable taking `char`.
/// @param emit Output character callback.
/// @param fmt Null-terminated narrow format string.
/// @param ap Variadic argument list.
/// @return Total number of characters emitted.
template <typename EmitFn> inline int formatPrintf(EmitFn&& emit, const char* fmt, VarArgs ap) noexcept
{
    return formatPrintfImpl<EmitFn&, char>(emit, fmt, ap);
}

/// @brief Format `ap` into wide characters using `emit`, per `swprintf` rules.
/// @tparam EmitFn Callable taking `wchar_t`.
/// @param emit Output wide character callback.
/// @param fmt Null-terminated wide format string.
/// @param ap Variadic argument list.
/// @return Total number of wide characters emitted.
template <typename EmitFn> inline int formatWPrintf(EmitFn&& emit, const wchar_t* fmt, VarArgs ap) noexcept
{
    return formatWPrintfImpl(emit, fmt, ap);
}

/// @brief Parse formatted input from `io` into `ap`.
/// @tparam Io `ScanfIo` callback bundle type.
/// @param io Bundled input and heap callbacks.
/// @param fmt Null-terminated `scanf` format string.
/// @param ap Variadic destination argument list.
/// @return Assigned item count, or `-1` (`EOF`) on input failure before first assignment.
template <typename Io> inline int parseScanf(Io io, const char* fmt, VarArgs ap) noexcept
{
    if (fmt == nullptr)
        return -1;
    VarArgs args;
    va_copy(args, ap); // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C ABI
    detail::ScanfEngine<Io> engine(io);
    const int rc = engine.run(fmt, args);
    va_end(args);
    return rc;
}

/// @brief Convenience overload of `parseScanf` without a `%m` deallocator callback.
/// @tparam GetFn Callable returning next `int` byte or `-1` on end of stream.
/// @tparam UngetFn Callable accepting one `int` byte to push back.
/// @tparam AllocFn Callable allocating `size_t` bytes for `%m` outputs.
/// @param getc Input byte callback.
/// @param ungetc Pushback byte callback.
/// @param alloc Heap allocator callback for `%m` outputs.
/// @param fmt Null-terminated `scanf` format string.
/// @param ap Variadic destination argument list.
/// @return Assigned item count, or `-1` (`EOF`) on input failure before first assignment.
template <typename GetFn, typename UngetFn, typename AllocFn>
inline int parseScanf(GetFn&& getc, UngetFn&& ungetc, AllocFn&& alloc, const char* fmt, VarArgs ap) noexcept
{
    return parseScanf(makeScanfIo(getc, ungetc, alloc, [](void*) noexcept { }), fmt, ap);
}

} // namespace victorios::libc
