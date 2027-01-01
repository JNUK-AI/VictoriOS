#pragma once

#include "victorios/libc/FormatSpec.hpp"
#include "victorios/libc/ScanfOps.hpp"
#include "victorios/libc/StdlibOps.hpp"
#include "victorios/libc/StringOps.hpp"

#include <stdarg.h> // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C ABI
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

/// @brief Freestanding `printf` formatting and `scanf` parsing engines.
namespace victorios::libc {

/// @brief Internal `printf` conversion emission helpers.
namespace detail {

/// @brief Round a binary mantissa to `keepBits` bits using round-to-nearest-even.
/// @param mant Raw mantissa bits.
/// @param mantBits Total bit width of `mant`.
/// @param keepBits Target bit width (`<= mantBits`).
/// @return Rounded mantissa shifted right by `mantBits - keepBits`.
/// @satisfies POSIX-2024-C17-001-104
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
/// @satisfies POSIX-2024-C17-001-104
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
/// @satisfies POSIX-2024-C17-001-104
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
/// @satisfies POSIX-2024-C17-001-104
inline void buildHexFloatText(const HexFloatArgs& hf, int precision, HexFloatText& out) noexcept
{
    out = HexFloatText {};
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
/// @satisfies POSIX-2024-C17-001-104
inline int formatExponentRev(int expVal, int minDigits, char& expSign, char* expBuf) noexcept
{
    expSign     = (expVal < 0) ? '-' : '+';
    uint32_t ae = (expVal < 0) ? (static_cast<uint32_t>(-(expVal + 1)) + 1U) : static_cast<uint32_t>(expVal);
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
/// @satisfies POSIX-2024-C17-001-104
template <typename EmitFn>
inline void emitHexFloatBody(
    EmitFn& emit, const HexFloatArgs& hf, const HexFloatText& txt, bool altForm, int& total) noexcept
{
    char expBuf[16] {};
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
/// @satisfies POSIX-2024-C17-001-104
inline int computeHexFloatPad(const HexFloatText& txt, char signCh, const PrintfSpec& sp) noexcept
{
    char expBuf[16] {};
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
/// @satisfies POSIX-2024-C17-001-104
template <typename EmitFn>
inline void emitHexFloat(EmitFn& emit, const HexFloatArgs& hf, const PrintfSpec& sp, int& total) noexcept
{
    const char signCh = selectSignChar(hf.negative, sp);
    HexFloatText txt {};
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
/// @satisfies POSIX-2024-C17-001-104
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
/// @satisfies POSIX-2024-C17-001-104
inline int formatDoubleSci(double val, const DoubleBodyOpt& opt, char* body) noexcept
{
    const int e10 = ((__builtin_bit_cast(uint64_t, val) & 0x7FFFFFFFFFFFFFFFULL) == 0ULL) ? 0 : decExpOfDouble(val);
    BigInt scaled {};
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
    char eb[16] {};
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
/// @satisfies POSIX-2024-STR-001-09
inline int formatDoubleFixed(double val, const DoubleBodyOpt& opt, char* body) noexcept
{
    BigInt scaled {};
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
/// @satisfies POSIX-2024-STR-001-09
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
/// @satisfies POSIX-2024-STR-001-09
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
/// @satisfies POSIX-2024-STR-001-09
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
/// @satisfies POSIX-2024-STR-001-09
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
/// @satisfies POSIX-2024-STR-001-09
template <typename EmitFn> inline void emitDouble(EmitFn& emit, double val, const PrintfSpec& sp, int& total) noexcept
{
    const bool upper    = ((sp.spec == 'F') || (sp.spec == 'E') || (sp.spec == 'G'));
    const bool negative = __builtin_signbit(val) != 0;
    if (negative)
        val = -val;
    char body[3400] {};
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

/// @brief Decode and emit a multibyte `%s` string to a wide-character `emit` sink.
/// @tparam EmitFn Output wide sink callable.
/// @param emit Wide character sink callback.
/// @param sp Parsed format specification.
/// @param s Null-terminated narrow string (or null).
/// @param total Running emitted character counter.
/// @satisfies POSIX-2024-STR-001-09
template <typename EmitFn>
inline void emitPrintfMbToWide(EmitFn& emit, const PrintfSpec& sp, const char* s, int& total) noexcept
{
    if (s == nullptr)
        s = "(null)";
    wchar_t wbuf[512] {};
    size_t wlen = 0U;
    mbstate_t mb {};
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
/// @satisfies POSIX-2024-STR-001-09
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
/// @satisfies POSIX-2024-STR-001-09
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
/// @satisfies POSIX-2024-STR-001-09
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
    const uint64_t mag = neg ? (static_cast<uint64_t>(-(sval + 1LL)) + 1ULL) : static_cast<uint64_t>(sval);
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
/// @satisfies POSIX-2024-C17-001-125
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
/// @satisfies POSIX-2024-C17-001-125
template <typename EmitFn>
inline void emitPrintfLongDoubleHex(EmitFn& emit, const PrintfSpec& sp, long double ld, int& total) noexcept
{
    struct LdRepr {
        uint64_t m;
        uint16_t se;
        uint16_t pad[3];
    } repr {};
    __builtin_memcpy(&repr, &ld, sizeof(repr));
    const bool neg    = (repr.se & 0x8000U) != 0U;
    const int be      = static_cast<int>(repr.se & 0x7FFFU);
    const bool msbSet = (repr.m & (1ULL << 63U)) != 0ULL;
    const bool upperA = (sp.spec == 'A');
    if ((be == 0x7FFF) || ((be > 0) && !msbSet)) {
        const bool isInf  = ((be == 0x7FFF) && (repr.m == (1ULL << 63U)));
        const char* str   = isInf ? (upperA ? "INF" : "inf") : (upperA ? "NAN" : "nan");
        const char signCh = selectSignChar(neg, sp);
        char buf[4] {};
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
/// @satisfies POSIX-2024-C17-001-125
template <typename EmitFn>
inline void emitPrintfHexFloat(EmitFn& emit, const PrintfSpec& sp, VarArgs& args, int& total) noexcept
{
    if constexpr (sizeof(long double) >= 16U) {
        if (sp.lenMod == LengthMod::LongDouble) {
            emitPrintfLongDoubleHex(emit, sp, va_arg(args, long double), total);
            return;
        }
    }
    const double dval
        = (sp.lenMod == LengthMod::LongDouble) ? static_cast<double>(va_arg(args, long double)) : va_arg(args, double);
    uint64_t bits = 0ULL;
    __builtin_memcpy(&bits, &dval, sizeof(bits));
    const bool neg = (bits >> 63U) != 0ULL;
    const int be   = static_cast<int>((bits >> 52U) & 0x7FFULL);
    uint64_t m     = bits & 0xFFFFFFFFFFFFFULL;
    const int e    = (be == 0) ? -1022 : (be - 1023);
    if (be != 0)
        m |= (1ULL << 52U);
    emitHexFloat(emit, HexFloatArgs { neg, m, 53, e, sp.spec == 'A' }, sp, total);
}

/// @brief Dispatch numeric `printf` specifiers (`p`, `d`, `i`, `u`, `o`, `x`, `X`, `a`, `A`, `f`, `e`, `g`).
/// @tparam EmitFn Output sink callable.
/// @param emit Character sink callback.
/// @param sp Parsed format specification.
/// @param args Active variadic argument list.
/// @param total Running emitted character counter.
/// @return True when `sp.spec` was handled.
/// @satisfies POSIX-2024-C17-001-125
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
/// @satisfies POSIX-2024-C17-001-125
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

} // namespace detail

/// @brief Format `fmt` with `ap` and write characters through `emit`.
/// @tparam EmitFn Callable accepting one character.
/// @tparam CharT Format string character type (`char` or `wchar_t`).
/// @param emit Output character callback.
/// @param fmt Null-terminated `printf` format string.
/// @param ap Variadic argument list.
/// @return Total number of characters emitted.
/// @satisfies POSIX-2024-C17-001-125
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
        detail::PrintfSpec sp {};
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
/// @satisfies POSIX-2024-C17-001-125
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
/// @satisfies POSIX-2024-C17-001-125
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
/// @satisfies POSIX-2024-C17-001-125
template <typename EmitFn> inline int formatWPrintf(EmitFn&& emit, const wchar_t* fmt, VarArgs ap) noexcept
{
    return formatWPrintfImpl(emit, fmt, ap);
}

} // namespace victorios::libc
