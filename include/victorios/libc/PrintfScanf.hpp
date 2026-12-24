#pragma once

#include "victorios/libc/StdlibOps.hpp"
#include "victorios/libc/StringOps.hpp"

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

/// @brief Freestanding `printf` formatting and `scanf` parsing engines.
namespace victorios::libc {

/// @brief Length modifier tags shared by `formatPrintf` and `parseScanf`.
enum class LengthMod : uint8_t {
    None = 0U,
    Char = 1U,
    Short = 2U,
    Long = 3U,
    LongLong = 4U,
    SizeT = 5U,
    PtrDiffT = 6U,
    IntMax = 7U,
    /// @brief `L` length modifier for `long double`.
    LongDouble = 8U
};

/// @brief Internal formatting helpers for `formatPrintf` and `parseScanf`.
namespace detail {

    /// @brief Saturating maximum signed 32-bit character count returned by `formatPrintf`.
    inline constexpr int kMaxPrintfCount = 2147483647;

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
    template <typename EmitFn>
    inline void emitPad(EmitFn& emit, char ch, int count, int& total) noexcept
    {
        for (int i = 0; i < count; ++i) {
            emit(ch);
            addEmitted(total);
        }
    }

    /// @brief Emit a formatted signed or unsigned integer with padding and prefix.
    /// @tparam EmitFn Callable taking `char`.
    /// @param emit Character sink callback.
    /// @param mag Unsigned magnitude to format.
    /// @param negative True when negative sign applies.
    /// @param base Numeric base (`8`, `10`, `16`).
    /// @param uppercase True for uppercase hex digits.
    /// @param leftAlign True for `-` flag.
    /// @param plusSign True for `+` flag.
    /// @param spaceSign True for space flag.
    /// @param altForm True for `#` flag.
    /// @param zeroPad True for `0` flag.
    /// @param width Minimum field width.
    /// @param precision Minimum digit precision, or `-1` when unspecified.
    /// @param total Running emitted character counter.
    template <typename EmitFn>
    inline void emitInteger(EmitFn& emit, uint64_t mag, bool negative, unsigned int base, bool uppercase,
        bool leftAlign, bool plusSign, bool spaceSign, bool altForm, bool zeroPad, int width, int precision,
        int& total) noexcept
    {
        char digits[64] { };
        int dlen = 0;
        if (mag == 0ULL) {
            if (precision != 0)
                digits[dlen++] = '0';
        } else if (base == 10U) {
            static constexpr char kDigitPairs[201] = "0001020304050607080910111213141516171819"
                                                     "2021222324252627282930313233343536373839"
                                                     "4041424344454647484950515253545556575859"
                                                     "6061626364656667686970717273747576777879"
                                                     "8081828384858687888990919293949596979899";
            while (mag >= 100ULL) {
                const uint64_t rem = (mag % 100ULL) * 2ULL;
                mag /= 100ULL;
                digits[dlen++] = kDigitPairs[rem + 1U];
                digits[dlen++] = kDigitPairs[rem];
            }
            if (mag >= 10ULL) {
                const uint64_t idx = mag * 2ULL;
                digits[dlen++] = kDigitPairs[idx + 1U];
                digits[dlen++] = kDigitPairs[idx];
            } else {
                digits[dlen++] = static_cast<char>('0' + mag);
            }
        } else if (base == 16U) {
            const char* table = uppercase ? "0123456789ABCDEF" : "0123456789abcdef";
            while (mag > 0ULL) {
                digits[dlen++] = table[mag & 0xFULL];
                mag >>= 4U;
            }
        } else if (base == 8U) {
            while (mag > 0ULL) {
                digits[dlen++] = static_cast<char>('0' + (mag & 0x7ULL));
                mag >>= 3U;
            }
        } else {
            const char* table = uppercase ? "0123456789ABCDEF" : "0123456789abcdef";
            while (mag > 0ULL) {
                digits[dlen++] = table[mag % base];
                mag /= base;
            }
        }

        char prefix[3] { };
        int plen = 0;
        if (negative)
            prefix[plen++] = '-';
        else if (plusSign)
            prefix[plen++] = '+';
        else if (spaceSign)
            prefix[plen++] = ' ';

        if (altForm) {
            if (base == 8U && (dlen == 0 || digits[dlen - 1] != '0'))
                prefix[plen++] = '0';
            else if (base == 16U && (dlen > 0 && !(dlen == 1 && digits[0] == '0'))) {
                prefix[plen++] = '0';
                prefix[plen++] = uppercase ? 'X' : 'x';
            }
        }

        const int zeroPrec = (precision > dlen) ? (precision - dlen) : 0;
        const int64_t contentLen64
            = static_cast<int64_t>(plen) + static_cast<int64_t>(zeroPrec) + static_cast<int64_t>(dlen);
        const int64_t padLen64 = (static_cast<int64_t>(width) > contentLen64)
            ? (static_cast<int64_t>(width) - contentLen64)
            : 0LL;
        const int padLen = padLen64 > kMaxPrintfCount ? kMaxPrintfCount : static_cast<int>(padLen64);
        const bool useZeroPad = zeroPad && !leftAlign && precision < 0;

        if (!leftAlign && !useZeroPad)
            emitPad(emit, ' ', padLen, total);

        for (int i = 0; i < plen; ++i) {
            emit(prefix[i]);
            addEmitted(total);
        }

        if (useZeroPad)
            emitPad(emit, '0', padLen, total);
        emitPad(emit, '0', zeroPrec, total);

        for (int i = dlen - 1; i >= 0; --i) {
            emit(digits[i]);
            addEmitted(total);
        }

        if (leftAlign)
            emitPad(emit, ' ', padLen, total);
    }

    /// @brief Format a normalised mantissa as a hexadecimal float (`%a` style).
    /// @tparam EmitFn Callable taking `char`.
    /// @param emit Character sink callback.
    /// @param negative True when the value is negative.
    /// @param m Mantissa with the top bit set (bit `mantBits - 1`), or zero.
    /// @param mantBits Mantissa width in bits (53 for `double`, 64 for `long double`).
    /// @param e Binary exponent of the leading bit (value is `m * 2^(e - mantBits + 1)`).
    /// @param upper True for `%A`.
    /// @param leftAlign True for `-` flag.
    /// @param plusSign True for `+` flag.
    /// @param spaceSign True for space flag.
    /// @param altForm True for `#` flag.
    /// @param zeroPad True for `0` flag.
    /// @param width Minimum field width.
    /// @param precision Hex digits after the point, or `-1` for exact minimal.
    /// @param total Running emitted character counter.
    template <typename EmitFn>
    inline void emitHexFloat(EmitFn& emit, bool negative, uint64_t m, int mantBits, int e, bool upper,
        bool leftAlign, bool plusSign, bool spaceSign, bool altForm, bool zeroPad, int width, int precision,
        int& total) noexcept
    {
        char signCh = '\0';
        if (negative)
            signCh = '-';
        else if (plusSign)
            signCh = '+';
        else if (spaceSign)
            signCh = ' ';

        const char* hexd = upper ? "0123456789ABCDEF" : "0123456789abcdef";
        char leadCh = '0';
        char fracBuf[20] { };
        int sigFrac = 0;
        int trailZeros = 0;
        int printedExp = 0;

        if (m == 0ULL) {
            if (precision > 0)
                trailZeros = precision;
        } else {
            const int leadBitsW = 1; // Leading hex digit width (1 bit for both double and x87 long double).
            int keepBits = mantBits; // Bits kept after rounding.
            if (precision >= 0 && precision < mantBits && leadBitsW + 4 * precision < mantBits)
                keepBits = leadBitsW + 4 * precision;
            const int drop = mantBits - keepBits;
            uint64_t q = m;
            if (drop > 0) {
                const uint64_t r = m & ((1ULL << drop) - 1ULL);
                q = m >> drop;
                const uint64_t half = 1ULL << (drop - 1);
                if (r > half || (r == half && (q & 1ULL) != 0ULL))
                    ++q; // May carry to 2x the leading digit; that prints as 0x2p+e.
            }
            const int leadBits = 1;
            const int leadShift = keepBits - leadBits;
            const int availFrac = (keepBits - leadBits + 3) / 4;
            leadCh = hexd[(q >> leadShift) & 0xFU];
            const int emitAvail = (precision >= 0 && precision < availFrac) ? precision : availFrac;
            for (int i = 1; i <= emitAvail && sigFrac < static_cast<int>(sizeof(fracBuf)); ++i) {
                const int shift = leadShift - 4 * i;
                unsigned int nib = 0U;
                if (shift >= 0)
                    nib = static_cast<unsigned int>((q >> shift) & 0xFU);
                else if (shift > -4)
                    nib = static_cast<unsigned int>((q << (-shift)) & 0xFU);
                fracBuf[sigFrac++] = hexd[nib];
            }
            if (precision < 0) {
                while (sigFrac > 0 && fracBuf[sigFrac - 1] == '0')
                    --sigFrac;
            } else if (precision > sigFrac) {
                trailZeros = precision - sigFrac;
            }
            printedExp = e - leadBits + 1; // Value is lead * 2^printedExp.
        }

        char expBuf[16] { };
        int expLen = 0;
        const char expSign = (printedExp < 0) ? '-' : '+';
        uint32_t ae = (printedExp < 0) ? (0U - static_cast<uint32_t>(printedExp))
                                       : static_cast<uint32_t>(printedExp);
        if (ae == 0U)
            expBuf[expLen++] = '0';
        while (ae > 0U && expLen < static_cast<int>(sizeof(expBuf))) {
            expBuf[expLen++] = static_cast<char>('0' + (ae % 10U));
            ae /= 10U;
        }

        const bool hasDot = (sigFrac > 0 || trailZeros > 0 || altForm);
        const int64_t signLen = (signCh != '\0') ? 1LL : 0LL;
        // "0x" + lead + optional '.' + frac + trailZeros + "p" + expSign + expDigits.
        const int64_t bodyLen = 2LL + 1LL + (hasDot ? 1LL : 0LL) + static_cast<int64_t>(sigFrac)
            + static_cast<int64_t>(trailZeros) + 2LL + static_cast<int64_t>(expLen);
        const int64_t padLen64 = (static_cast<int64_t>(width) > (signLen + bodyLen))
            ? (static_cast<int64_t>(width) - signLen - bodyLen)
            : 0LL;
        const int padLen = padLen64 > 0x7FFFFFFFLL ? 0x7FFFFFFF : static_cast<int>(padLen64);

        if (!leftAlign && !zeroPad)
            emitPad(emit, ' ', padLen, total);
        if (signCh != '\0') {
            emit(signCh);
            addEmitted(total);
        }
        if (!leftAlign && zeroPad)
            emitPad(emit, '0', padLen, total);
        emit('0');
        addEmitted(total);
        emit(upper ? 'X' : 'x');
        addEmitted(total);
        emit(leadCh);
        addEmitted(total);
        if (hasDot) {
            emit('.');
            addEmitted(total);
            for (int i = 0; i < sigFrac; ++i) {
                emit(fracBuf[i]);
                addEmitted(total);
            }
            emitPad(emit, '0', trailZeros, total);
        }
        emit(upper ? 'P' : 'p');
        addEmitted(total);
        emit(expSign);
        addEmitted(total);
        while (expLen > 0) {
            emit(expBuf[--expLen]);
            addEmitted(total);
        }
        if (leftAlign)
            emitPad(emit, ' ', padLen, total);
    }

    /// @brief Format a finite or special `IEEE-754` `double` into a scratch buffer.
    /// @tparam EmitFn Callable taking `char`.
    /// @param emit Character sink callback.
    /// @param val Floating-point value.
    /// @param spec Conversion character (`f`, `F`, `e`, `E`, `g`, `G`).
    /// @param leftAlign True for `-` flag.
    /// @param plusSign True for `+` flag.
    /// @param spaceSign True for space flag.
    /// @param altForm True for `#` flag.
    /// @param zeroPad True for `0` flag.
    /// @param width Minimum field width.
    /// @param precision Requested precision, or `-1` for default `6`.
    /// @param total Running emitted character counter.
    template <typename EmitFn>
    inline void emitDouble(EmitFn& emit, double val, char spec, bool leftAlign, bool plusSign, bool spaceSign,
        bool altForm, bool zeroPad, int width, int precision, int& total) noexcept
    {
        const bool upper = (spec == 'F' || spec == 'E' || spec == 'G');
        const bool negative = __builtin_signbit(val) != 0;
        if (negative)
            val = -val;

        char signCh = '\0';
        if (negative)
            signCh = '-';
        else if (plusSign)
            signCh = '+';
        else if (spaceSign)
            signCh = ' ';

        char body[3400] { };
        int blen = 0;

        if (__builtin_isnan(val)) {
            const char* s = upper ? "NAN" : "nan";
            for (int i = 0; i < 3; ++i)
                body[blen++] = s[i];
            zeroPad = false;
        } else if (__builtin_isinf(val)) {
            const char* s = upper ? "INF" : "inf";
            for (int i = 0; i < 3; ++i)
                body[blen++] = s[i];
            zeroPad = false;
        } else {
            int prec = (precision < 0) ? 6 : precision;
            if (prec > 3000)
                prec = 3000;

            char effSpec = spec;
            bool stripTrailingZeros = false;
            int e10 = 0;
            if (spec == 'g' || spec == 'G') {
                const int sig = (prec == 0) ? 1 : prec;
                e10 = (val == 0.0) ? 0 : decExpOfDouble(val);
                if (e10 < -4 || e10 >= sig) {
                    effSpec = upper ? 'E' : 'e';
                    prec = sig - 1;
                } else {
                    effSpec = upper ? 'F' : 'f';
                    prec = sig - 1 - e10;
                    if (prec < 0)
                        prec = 0;
                }
                stripTrailingZeros = !altForm;
            }

            if (effSpec == 'e' || effSpec == 'E') {
                if (val != 0.0)
                    e10 = decExpOfDouble(val);
                BigInt scaled { };
                bigDoubleScaled(val, prec - e10, scaled);
                char digs[3600];
                int nd = bigToDecStr(scaled, digs);
                if (nd == 0)
                    digs[nd++] = '0';
                const int leadExp = (val == 0.0) ? 0 : (e10 - prec + nd - 1);
                body[blen++] = digs[0];
                if (prec > 0 || altForm)
                    body[blen++] = '.';
                for (int i = 1; i <= prec; ++i)
                    body[blen++] = (i < nd) ? digs[i] : '0';
                if (stripTrailingZeros && prec > 0) {
                    while (blen > 0 && body[blen - 1] == '0')
                        --blen;
                    if (blen > 0 && body[blen - 1] == '.')
                        --blen;
                }
                body[blen++] = upper ? 'E' : 'e';
                body[blen++] = (leadExp < 0) ? '-' : '+';
                int absExp = (leadExp < 0) ? -leadExp : leadExp;
                char eb[8] { };
                int el = 0;
                if (absExp == 0)
                    eb[el++] = '0';
                while (absExp > 0) {
                    eb[el++] = static_cast<char>('0' + (absExp % 10));
                    absExp /= 10;
                }
                while (el < 2)
                    eb[el++] = '0';
                while (el > 0)
                    body[blen++] = eb[--el];
            } else {
                BigInt scaled { };
                bigDoubleScaled(val, prec, scaled);
                char digs[3600];
                int nd = bigToDecStr(scaled, digs);
                if (nd == 0) {
                    body[blen++] = '0';
                    if (prec > 0 || altForm) {
                        body[blen++] = '.';
                        for (int i = 0; i < prec; ++i)
                            body[blen++] = '0';
                    }
                } else if (nd <= prec) {
                    body[blen++] = '0';
                    if (prec > 0 || altForm) {
                        body[blen++] = '.';
                        for (int i = 0; i < prec - nd; ++i)
                            body[blen++] = '0';
                        for (int i = 0; i < nd; ++i)
                            body[blen++] = digs[i];
                    }
                } else {
                    for (int i = 0; i < nd - prec; ++i)
                        body[blen++] = digs[i];
                    if (prec > 0 || altForm) {
                        body[blen++] = '.';
                        for (int i = nd - prec; i < nd; ++i)
                            body[blen++] = digs[i];
                    }
                }
                if (stripTrailingZeros && prec > 0) {
                    while (blen > 0 && body[blen - 1] == '0')
                        --blen;
                    if (blen > 0 && body[blen - 1] == '.')
                        --blen;
                }
            }
        }

        const int signLen = (signCh != '\0') ? 1 : 0;
        const int padLen = (width > (signLen + blen)) ? (width - signLen - blen) : 0;
        if (!leftAlign && !zeroPad)
            emitPad(emit, ' ', padLen, total);
        if (signCh != '\0') {
            emit(signCh);
            addEmitted(total);
        }
        if (!leftAlign && zeroPad)
            emitPad(emit, '0', padLen, total);
        for (int i = 0; i < blen; ++i) {
            emit(body[i]);
            addEmitted(total);
        }
        if (leftAlign)
            emitPad(emit, ' ', padLen, total);
    }

    /// @brief Store a signed integer into a destination pointer selected by `lenMod`.
    /// @param dst Pointer argument popped from `va_list`.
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
    /// @param dst Pointer argument popped from `va_list`.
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

} // namespace detail

/// @brief Format `fmt` with `ap` and write characters through `emit`.
/// @tparam EmitFn Callable accepting one `char`.
/// @param emit Output character callback.
/// @param fmt Null-terminated `printf` format string.
/// @param ap Variadic argument list.
/// @return Total number of characters emitted.
template <typename EmitFn, typename CharT>
inline int formatPrintfImpl(EmitFn&& emit, const CharT* fmt, va_list ap) noexcept
{
    if (fmt == nullptr)
        return -1;
    va_list args;
    va_copy(args, ap);
    int total = 0;

    while (*fmt != '\0') {
        if (*fmt != '%') {
            emit(*fmt++);
            detail::addEmitted(total);
            continue;
        }
        ++fmt;

        bool leftAlign = false;
        bool plusSign = false;
        bool spaceSign = false;
        bool altForm = false;
        bool zeroPad = false;

        for (;; ++fmt) {
            if (*fmt == '-')
                leftAlign = true;
            else if (*fmt == '+')
                plusSign = true;
            else if (*fmt == ' ')
                spaceSign = true;
            else if (*fmt == '#')
                altForm = true;
            else if (*fmt == '0')
                zeroPad = true;
            else
                break;
        }

        int width = 0;
        if (*fmt == '*') {
            ++fmt;
            width = va_arg(args, int);
            if (width < 0) {
                leftAlign = true;
                const int64_t negW = -static_cast<int64_t>(width);
                width = negW > detail::kMaxPrintfCount ? detail::kMaxPrintfCount : static_cast<int>(negW);
            }
        } else {
            int64_t parsedW = 0LL;
            while (isDigit(static_cast<uint8_t>(*fmt))) {
                parsedW = parsedW * 10LL + static_cast<int64_t>(*fmt - '0');
                if (parsedW > detail::kMaxPrintfCount)
                    parsedW = detail::kMaxPrintfCount;
                ++fmt;
            }
            width = static_cast<int>(parsedW);
        }

        int precision = -1;
        if (*fmt == '.') {
            ++fmt;
            if (*fmt == '*') {
                ++fmt;
                precision = va_arg(args, int);
                if (precision < 0)
                    precision = -1;
            } else {
                int64_t parsedP = 0LL;
                while (isDigit(static_cast<uint8_t>(*fmt))) {
                    parsedP = parsedP * 10LL + static_cast<int64_t>(*fmt - '0');
                    if (parsedP > detail::kMaxPrintfCount)
                        parsedP = detail::kMaxPrintfCount;
                    ++fmt;
                }
                precision = static_cast<int>(parsedP);
            }
        }

        LengthMod lenMod = LengthMod::None;
        if (*fmt == 'h') {
            ++fmt;
            if (*fmt == 'h') {
                ++fmt;
                lenMod = LengthMod::Char;
            } else {
                lenMod = LengthMod::Short;
            }
        } else if (*fmt == 'l') {
            ++fmt;
            if (*fmt == 'l') {
                ++fmt;
                lenMod = LengthMod::LongLong;
            } else {
                lenMod = LengthMod::Long;
            }
        } else if (*fmt == 'z') {
            ++fmt;
            lenMod = LengthMod::SizeT;
        } else if (*fmt == 't') {
            ++fmt;
            lenMod = LengthMod::PtrDiffT;
        } else if (*fmt == 'j') {
            ++fmt;
            lenMod = LengthMod::IntMax;
        } else if (*fmt == 'L') {
            ++fmt;
            lenMod = LengthMod::LongDouble;
        }

        const CharT spec = *fmt;
        if (spec == '\0')
            break;
        ++fmt;

        if (spec == '%') {
            emit('%');
            detail::addEmitted(total);
            continue;
        }

        if (spec == 'c') {
            const int pad = (width > 1) ? (width - 1) : 0;
            if (!leftAlign)
                detail::emitPad(emit, ' ', pad, total);
            if constexpr (sizeof(CharT) > 1) {
                if (lenMod == LengthMod::Long)
                    emit(static_cast<CharT>(va_arg(args, wint_t)));
                else
                    emit(static_cast<CharT>(static_cast<wchar_t>(va_arg(args, int))));
            } else {
                emit(static_cast<CharT>(static_cast<char>(va_arg(args, int))));
            }
            detail::addEmitted(total);
            if (leftAlign)
                detail::emitPad(emit, ' ', pad, total);
            continue;
        }

        if (spec == 's') {
            if constexpr (sizeof(CharT) > 1) {
                if (lenMod == LengthMod::Long) {
                    const wchar_t* ws = va_arg(args, const wchar_t*);
                    if (ws == nullptr)
                        ws = L"(null)";
                    size_t wlen = 0U;
                    while (ws[wlen] != L'\0' && (precision < 0 || wlen < static_cast<size_t>(precision)))
                        ++wlen;
                    const int clampedWlen = wlen > static_cast<size_t>(detail::kMaxPrintfCount)
                        ? detail::kMaxPrintfCount
                        : static_cast<int>(wlen);
                    const int pad = (width > clampedWlen) ? (width - clampedWlen) : 0;
                    if (!leftAlign)
                        detail::emitPad(emit, ' ', pad, total);
                    for (size_t i = 0U; i < wlen; ++i) {
                        emit(static_cast<CharT>(ws[i]));
                        detail::addEmitted(total);
                    }
                    if (leftAlign)
                        detail::emitPad(emit, ' ', pad, total);
                    continue;
                }
                // Narrow string: decode multibyte sequence into wide characters.
                const char* s = va_arg(args, const char*);
                if (s == nullptr)
                    s = "(null)";
                wchar_t wbuf[512];
                size_t wlen = 0U;
                mbstate_t mb { };
                const char* cur = s;
                while (*cur != '\0' && wlen < 512U
                    && (precision < 0 || wlen < static_cast<size_t>(precision))) {
                    wchar_t wc = 0;
                    const size_t r = mbrtowc(&wc, cur, strLen(cur), &mb);
                    if (r == 0U || r == static_cast<size_t>(-1) || r == static_cast<size_t>(-2))
                        break;
                    wbuf[wlen++] = wc;
                    cur += r;
                }
                const int pad = (width > static_cast<int>(wlen)) ? (width - static_cast<int>(wlen)) : 0;
                if (!leftAlign)
                    detail::emitPad(emit, ' ', pad, total);
                for (size_t i = 0U; i < wlen; ++i) {
                    emit(static_cast<CharT>(wbuf[i]));
                    detail::addEmitted(total);
                }
                if (leftAlign)
                    detail::emitPad(emit, ' ', pad, total);
                continue;
            } else {
                const char* s = va_arg(args, const char*);
                if (s == nullptr)
                    s = "(null)";
                const size_t slen = (precision >= 0) ? strNlen(s, static_cast<size_t>(precision))
                                                     : strLen(s);
                const int clampedSlen = slen > static_cast<size_t>(detail::kMaxPrintfCount)
                    ? detail::kMaxPrintfCount
                    : static_cast<int>(slen);
                const int pad = (width > clampedSlen) ? (width - clampedSlen) : 0;
                if (!leftAlign)
                    detail::emitPad(emit, ' ', pad, total);
                for (size_t i = 0U; i < slen; ++i) {
                    emit(s[i]);
                    detail::addEmitted(total);
                }
                if (leftAlign)
                    detail::emitPad(emit, ' ', pad, total);
                continue;
            }
        }

        if (spec == 'n') {
            switch (lenMod) {
            case LengthMod::Char: {
                auto* out = va_arg(args, signed char*);
                if (out != nullptr)
                    *out = static_cast<signed char>(total);
                break;
            }
            case LengthMod::Short: {
                auto* out = va_arg(args, short*);
                if (out != nullptr)
                    *out = static_cast<short>(total);
                break;
            }
            case LengthMod::Long: {
                auto* out = va_arg(args, long*);
                if (out != nullptr)
                    *out = static_cast<long>(total);
                break;
            }
            case LengthMod::LongLong: {
                auto* out = va_arg(args, long long*);
                if (out != nullptr)
                    *out = static_cast<long long>(total);
                break;
            }
            case LengthMod::SizeT: {
                auto* out = va_arg(args, size_t*);
                if (out != nullptr)
                    *out = static_cast<size_t>(total);
                break;
            }
            case LengthMod::IntMax: {
                auto* out = va_arg(args, uintmax_t*);
                if (out != nullptr)
                    *out = static_cast<uintmax_t>(total);
                break;
            }
            default: {
                int* outPtr = va_arg(args, int*);
                if (outPtr != nullptr)
                    *outPtr = total;
                break;
            }
            }
            continue;
        }

        if (spec == 'p') {
            const uintptr_t ptrVal = reinterpret_cast<uintptr_t>(va_arg(args, void*));
            if (ptrVal == 0U) {
                const char* nilStr = "(nil)";
                const int pad = (width > 5) ? (width - 5) : 0;
                if (!leftAlign)
                    detail::emitPad(emit, ' ', pad, total);
                for (int i = 0; i < 5; ++i) {
                    emit(nilStr[i]);
                    detail::addEmitted(total);
                }
                if (leftAlign)
                    detail::emitPad(emit, ' ', pad, total);
            } else {
                detail::emitInteger(emit, static_cast<uint64_t>(ptrVal), false, 16U, false, leftAlign, false,
                    false, true, zeroPad, width, precision, total);
            }
            continue;
        }

        if (spec == 'd' || spec == 'i') {
            int64_t sval = 0LL;
            switch (lenMod) {
            case LengthMod::Long:
            case LengthMod::SizeT:
            case LengthMod::PtrDiffT:
            case LengthMod::IntMax:
                sval = static_cast<int64_t>(va_arg(args, long));
                break;
            case LengthMod::LongLong:
                sval = static_cast<int64_t>(va_arg(args, long long));
                break;
            default:
                sval = static_cast<int64_t>(va_arg(args, int));
                if (lenMod == LengthMod::Char)
                    sval = static_cast<signed char>(sval);
                else if (lenMod == LengthMod::Short)
                    sval = static_cast<short>(sval);
                break;
            }
            const bool neg = sval < 0LL;
            const uint64_t mag = neg ? (0ULL - static_cast<uint64_t>(sval)) : static_cast<uint64_t>(sval);
            detail::emitInteger(emit, mag, neg, 10U, false, leftAlign, plusSign, spaceSign, false, zeroPad,
                width, precision, total);
            continue;
        }

        if (spec == 'u' || spec == 'o' || spec == 'x' || spec == 'X') {
            uint64_t uval = 0ULL;
            switch (lenMod) {
            case LengthMod::Long:
            case LengthMod::SizeT:
            case LengthMod::PtrDiffT:
            case LengthMod::IntMax:
                uval = static_cast<uint64_t>(va_arg(args, unsigned long));
                break;
            case LengthMod::LongLong:
                uval = static_cast<uint64_t>(va_arg(args, unsigned long long));
                break;
            default:
                uval = static_cast<uint64_t>(va_arg(args, unsigned int));
                if (lenMod == LengthMod::Char)
                    uval &= 0xFFULL;
                else if (lenMod == LengthMod::Short)
                    uval &= 0xFFFFULL;
                break;
            }
            const unsigned int base = (spec == 'o') ? 8U : ((spec == 'x' || spec == 'X') ? 16U : 10U);
            detail::emitInteger(emit, uval, false, base, spec == 'X', leftAlign, false, false, altForm,
                zeroPad, width, precision, total);
            continue;
        }

        if (spec == 'a' || spec == 'A') {
            const bool upperA = (spec == 'A');
            if (lenMod == LengthMod::LongDouble) {
                const long double ld = va_arg(args, long double);
                uint64_t m = 0ULL;
                __builtin_memcpy(&m, &ld, 8);
                uint16_t seRaw = 0;
                __builtin_memcpy(&seRaw, reinterpret_cast<const char*>(&ld) + 8, 2);
                const bool neg = (seRaw & 0x8000U) != 0U;
                const int be = static_cast<int>(seRaw & 0x7FFFU);
                const bool msbSet = (m & (1ULL << 63U)) != 0ULL;
                if (be == 0x7FFF || (be > 0 && !msbSet)) {
                    const bool isInf = (be == 0x7FFF && m == (1ULL << 63U));
                    const char* str = isInf ? (upperA ? "INF" : "inf") : (upperA ? "NAN" : "nan");
                    const char signCh = neg ? '-' : (plusSign ? '+' : (spaceSign ? ' ' : '\0'));
                    const int slen = (signCh != '\0' ? 1 : 0) + 3;
                    const int pad = (width > slen) ? (width - slen) : 0;
                    if (!leftAlign)
                        detail::emitPad(emit, ' ', pad, total);
                    if (signCh != '\0') {
                        emit(signCh);
                        detail::addEmitted(total);
                    }
                    for (int i = 0; i < 3; ++i) {
                        emit(str[i]);
                        detail::addEmitted(total);
                    }
                    if (leftAlign)
                        detail::emitPad(emit, ' ', pad, total);
                } else {
                    const int e = (be == 0) ? -16382 : (be - 16383);
                    detail::emitHexFloat(emit, neg, m, 64, e, upperA, leftAlign, plusSign, spaceSign,
                        altForm, zeroPad, width, precision, total);
                }
            } else {
                const double dval = va_arg(args, double);
                uint64_t bits = 0ULL;
                __builtin_memcpy(&bits, &dval, 8);
                const bool neg = (bits >> 63U) != 0ULL;
                const int be = static_cast<int>((bits >> 52U) & 0x7FFULL);
                uint64_t m = bits & 0xFFFFFFFFFFFFFULL;
                int e = 0;
                if (be == 0) {
                    e = -1022; // Subnormal: mantissa kept as-is.
                } else {
                    m |= (1ULL << 52U);
                    e = be - 1023;
                }
                detail::emitHexFloat(emit, neg, m, 53, e, upperA, leftAlign, plusSign, spaceSign,
                    altForm, zeroPad, width, precision, total);
            }
            continue;
        }

        if (spec == 'f' || spec == 'F' || spec == 'e' || spec == 'E' || spec == 'g' || spec == 'G') {
            const double dval = (lenMod == LengthMod::LongDouble)
                ? static_cast<double>(va_arg(args, long double))
                : va_arg(args, double);
            detail::emitDouble(emit, dval, spec, leftAlign, plusSign, spaceSign, altForm, zeroPad, width,
                precision, total);
            continue;
        }

        emit('%');
        emit(spec);
        detail::addEmitted(total, 2);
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
template <typename EmitFn>
inline int formatWPrintfImpl(EmitFn& emit, const wchar_t* fmt, va_list ap) noexcept
{
    return formatPrintfImpl<EmitFn&, wchar_t>(emit, fmt, ap);
}

/// @brief Format `ap` into narrow characters using `emit`, per `printf` rules.
/// @tparam EmitFn Callable taking `char`.
/// @param emit Output character callback.
/// @param fmt Null-terminated narrow format string.
/// @param ap Variadic argument list.
/// @return Total number of characters emitted.
template <typename EmitFn>
inline int formatPrintf(EmitFn&& emit, const char* fmt, va_list ap) noexcept
{
    return formatPrintfImpl<EmitFn&, char>(emit, fmt, ap);
}

/// @brief Format `ap` into wide characters using `emit`, per `swprintf` rules.
/// @tparam EmitFn Callable taking `wchar_t`.
/// @param emit Output wide character callback.
/// @param fmt Null-terminated wide format string.
/// @param ap Variadic argument list.
/// @return Total number of wide characters emitted.
template <typename EmitFn>
inline int formatWPrintf(EmitFn&& emit, const wchar_t* fmt, va_list ap) noexcept
{
    return formatWPrintfImpl(emit, fmt, ap);
}

/// @brief Parse formatted input from character stream `(getc, ungetc)` into `ap`.
/// @tparam GetFn Callable returning next `int` byte or `-1` on end of stream.
/// @tparam UngetFn Callable accepting one `int` byte to push back.
/// @tparam AllocFn Callable allocating `size_t` bytes for `%m` outputs.
/// @tparam FreeFn Callable releasing a pointer previously returned by `alloc`.
/// @param getc Input byte callback.
/// @param ungetc Pushback byte callback.
/// @param alloc Heap allocator callback for `%m`.
/// @param freeFn Heap deallocator callback for `%m` growth and failure cleanup.
/// @param fmt Null-terminated `scanf` format string.
/// @param ap Variadic destination argument list.
/// @return Assigned item count, or `-1` (`EOF`) on input failure before first assignment.
template <typename GetFn, typename UngetFn, typename AllocFn, typename FreeFn>
inline int parseScanf(GetFn&& getc, UngetFn&& ungetc, AllocFn&& alloc, FreeFn&& freeFn,
    const char* fmt, va_list ap) noexcept
{
    if (fmt == nullptr)
        return -1;
    va_list args;
    va_copy(args, ap);

    int assigned = 0;
    size_t consumed = 0U;

    auto nextCh = [&]() -> int {
        const int c = getc();
        if (c >= 0)
            ++consumed;
        return c;
    };
    auto pushCh = [&](int c) {
        if (c >= 0) {
            ungetc(c);
            if (consumed > 0U)
                --consumed;
        }
    };

    while (*fmt != '\0') {
        if (isSpace(static_cast<uint8_t>(*fmt))) {
            while (isSpace(static_cast<uint8_t>(*fmt)))
                ++fmt;
            int c = nextCh();
            while (c >= 0 && isSpace(c))
                c = nextCh();
            pushCh(c);
            continue;
        }

        if (*fmt != '%') {
            const int c = nextCh();
            if (c < 0) {
                va_end(args);
                return assigned > 0 ? assigned : -1;
            }
            if (c != static_cast<uint8_t>(*fmt)) {
                pushCh(c);
                va_end(args);
                return assigned;
            }
            ++fmt;
            continue;
        }

        ++fmt;
        if (*fmt == '%') {
            ++fmt;
            const int c = nextCh();
            if (c < 0) {
                va_end(args);
                return assigned > 0 ? assigned : -1;
            }
            if (c != '%') {
                pushCh(c);
                va_end(args);
                return assigned;
            }
            continue;
        }

        bool suppress = false;
        if (*fmt == '*') {
            suppress = true;
            ++fmt;
        }
        bool allocateBuf = false;
        if (*fmt == 'm') {
            allocateBuf = true;
            ++fmt;
        }

        size_t width = 0U;
        constexpr size_t kMaxScanfWidth = ~static_cast<size_t>(0U) / 10U - 1U;
        while (isDigit(static_cast<uint8_t>(*fmt))) {
            const size_t digit = static_cast<size_t>(*fmt - '0');
            width = (width <= kMaxScanfWidth) ? (width * 10U + digit) : ~static_cast<size_t>(0U);
            ++fmt;
        }
        if (*fmt == 'm') {
            allocateBuf = true;
            ++fmt;
        }

        LengthMod lenMod = LengthMod::None;
        if (*fmt == 'h') {
            ++fmt;
            if (*fmt == 'h') {
                ++fmt;
                lenMod = LengthMod::Char;
            } else {
                lenMod = LengthMod::Short;
            }
        } else if (*fmt == 'l') {
            ++fmt;
            if (*fmt == 'l') {
                ++fmt;
                lenMod = LengthMod::LongLong;
            } else {
                lenMod = LengthMod::Long;
            }
        } else if (*fmt == 'z') {
            ++fmt;
            lenMod = LengthMod::SizeT;
        } else if (*fmt == 't') {
            ++fmt;
            lenMod = LengthMod::PtrDiffT;
        } else if (*fmt == 'j') {
            ++fmt;
            lenMod = LengthMod::IntMax;
        } else if (*fmt == 'L') {
            ++fmt;
            lenMod = LengthMod::LongDouble;
        }

        const char spec = *fmt;
        if (spec == '\0')
            break;
        ++fmt;

        if (spec == 'n') {
            if (!suppress) {
                switch (lenMod) {
                case LengthMod::Char: {
                    auto* out = va_arg(args, signed char*);
                    if (out != nullptr)
                        *out = static_cast<signed char>(consumed);
                    break;
                }
                case LengthMod::Short: {
                    auto* out = va_arg(args, short*);
                    if (out != nullptr)
                        *out = static_cast<short>(consumed);
                    break;
                }
                case LengthMod::Long: {
                    auto* out = va_arg(args, long*);
                    if (out != nullptr)
                        *out = static_cast<long>(consumed);
                    break;
                }
                case LengthMod::LongLong: {
                    auto* out = va_arg(args, long long*);
                    if (out != nullptr)
                        *out = static_cast<long long>(consumed);
                    break;
                }
                case LengthMod::SizeT: {
                    auto* out = va_arg(args, size_t*);
                    if (out != nullptr)
                        *out = static_cast<size_t>(consumed);
                    break;
                }
                case LengthMod::IntMax: {
                    auto* out = va_arg(args, uintmax_t*);
                    if (out != nullptr)
                        *out = static_cast<uintmax_t>(consumed);
                    break;
                }
                default: {
                    int* out = va_arg(args, int*);
                    if (out != nullptr)
                        *out = static_cast<int>(consumed);
                    break;
                }
                }
            }
            continue;
        }

        if (spec == 'c') {
            const size_t count = (width == 0U) ? 1U : width;
            char* dst = (!suppress && !allocateBuf) ? va_arg(args, char*) : nullptr;
            char** mDst = (!suppress && allocateBuf) ? va_arg(args, char**) : nullptr;
            char* dynBuf = nullptr;
            if (mDst != nullptr) {
                dynBuf = static_cast<char*>(alloc(count));
                if (dynBuf == nullptr) {
                    va_end(args);
                    return assigned > 0 ? assigned : -1;
                }
            }
            size_t got = 0U;
            while (got < count) {
                const int c = nextCh();
                if (c < 0)
                    break;
                if (dst != nullptr)
                    dst[got] = static_cast<char>(c);
                else if (dynBuf != nullptr)
                    dynBuf[got] = static_cast<char>(c);
                ++got;
            }
            if (got < count) {
                if (dynBuf != nullptr)
                    freeFn(dynBuf);
                va_end(args);
                return assigned > 0 ? assigned : -1;
            }
            if (mDst != nullptr)
                *mDst = dynBuf;
            if (!suppress)
                ++assigned;
            continue;
        }

        if (spec == '[') {
            bool invert = false;
            if (*fmt == '^') {
                invert = true;
                ++fmt;
            }
            bool map[256] { };
            if (*fmt == ']') {
                map[static_cast<uint8_t>(']')] = true;
                ++fmt;
            }
            while (*fmt != '\0' && *fmt != ']') {
                const uint8_t start = static_cast<uint8_t>(*fmt++);
                if (*fmt == '-' && fmt[1] != '\0' && fmt[1] != ']') {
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

            const size_t maxRead = (width == 0U) ? static_cast<size_t>(-1) : width;
            char* dst = (!suppress && !allocateBuf) ? va_arg(args, char*) : nullptr;
            char** mDst = (!suppress && allocateBuf) ? va_arg(args, char**) : nullptr;
            size_t cap = 32U;
            char* dynBuf = (mDst != nullptr) ? static_cast<char*>(alloc(cap)) : nullptr;
            if (mDst != nullptr && dynBuf == nullptr) {
                va_end(args);
                return assigned > 0 ? assigned : -1;
            }
            size_t len = 0U;

            bool eofHit = false;
            bool allocFailed = false;
            while (len < maxRead) {
                const int c = nextCh();
                if (c < 0) {
                    eofHit = true;
                    break;
                }
                const bool inSet = map[static_cast<uint8_t>(c)] != invert;
                if (!inSet) {
                    pushCh(c);
                    break;
                }
                if (dst != nullptr) {
                    dst[len] = static_cast<char>(c);
                } else if (mDst != nullptr && dynBuf != nullptr) {
                    if (len + 2U >= cap) {
                        if (cap > (static_cast<size_t>(-1) / 2U)) {
                            allocFailed = true;
                            break;
                        }
                        const size_t nextCap = cap * 2U;
                        auto* grown = static_cast<char*>(alloc(nextCap));
                        if (grown == nullptr) {
                            allocFailed = true;
                            break;
                        }
                        (void)memCpy(grown, dynBuf, len);
                        freeFn(dynBuf);
                        dynBuf = grown;
                        cap = nextCap;
                    }
                    dynBuf[len] = static_cast<char>(c);
                }
                ++len;
            }
            if (allocFailed) {
                if (dynBuf != nullptr)
                    freeFn(dynBuf);
                va_end(args);
                return assigned > 0 ? assigned : -1;
            }
            if (len == 0U) {
                if (dynBuf != nullptr)
                    freeFn(dynBuf);
                va_end(args);
                // EOF before any input is an input failure; a first-character
                // mismatch is a matching failure returning the assigned count.
                if (eofHit && assigned == 0)
                    return -1;
                return assigned;
            }
            if (dst != nullptr)
                dst[len] = '\0';
            if (mDst != nullptr) {
                dynBuf[len] = '\0';
                *mDst = dynBuf;
            }
            if (!suppress)
                ++assigned;
            continue;
        }

        int c = nextCh();
        while (c >= 0 && isSpace(c))
            c = nextCh();
        if (c < 0) {
            va_end(args);
            return assigned > 0 ? assigned : -1;
        }
        pushCh(c);

        if (spec == 's') {
            const size_t maxRead = (width == 0U) ? static_cast<size_t>(-1) : width;
            char* dst = (!suppress && !allocateBuf) ? va_arg(args, char*) : nullptr;
            char** mDst = (!suppress && allocateBuf) ? va_arg(args, char**) : nullptr;
            size_t cap = 32U;
            char* dynBuf = (mDst != nullptr) ? static_cast<char*>(alloc(cap)) : nullptr;
            if (mDst != nullptr && dynBuf == nullptr) {
                va_end(args);
                return assigned > 0 ? assigned : -1;
            }
            size_t len = 0U;
            bool allocFailed = false;
            while (len < maxRead) {
                c = nextCh();
                if (c < 0 || isSpace(c)) {
                    pushCh(c);
                    break;
                }
                if (dst != nullptr) {
                    dst[len] = static_cast<char>(c);
                } else if (mDst != nullptr && dynBuf != nullptr) {
                    if (len + 2U >= cap) {
                        if (cap > (static_cast<size_t>(-1) / 2U)) {
                            allocFailed = true;
                            break;
                        }
                        const size_t nextCap = cap * 2U;
                        auto* grown = static_cast<char*>(alloc(nextCap));
                        if (grown == nullptr) {
                            allocFailed = true;
                            break;
                        }
                        (void)memCpy(grown, dynBuf, len);
                        freeFn(dynBuf);
                        dynBuf = grown;
                        cap = nextCap;
                    }
                    dynBuf[len] = static_cast<char>(c);
                }
                ++len;
            }
            if (allocFailed || len == 0U) {
                if (dynBuf != nullptr)
                    freeFn(dynBuf);
                va_end(args);
                if (allocFailed)
                    return assigned > 0 ? assigned : -1;
                return assigned;
            }
            if (dst != nullptr)
                dst[len] = '\0';
            if (mDst != nullptr) {
                dynBuf[len] = '\0';
                *mDst = dynBuf;
            }
            if (!suppress)
                ++assigned;
            continue;
        }

        if (spec == 'd' || spec == 'i' || spec == 'u' || spec == 'o' || spec == 'x' || spec == 'X' || spec == 'p') {
            char tok[128] { };
            const size_t maxTok = (width == 0U || width >= sizeof(tok)) ? (sizeof(tok) - 1U) : width;
            size_t tlen = 0U;
            c = nextCh();
            if (tlen < maxTok && (c == '+' || c == '-')) {
                tok[tlen++] = static_cast<char>(c);
                c = nextCh();
            }
            int base = (spec == 'o') ? 8 : ((spec == 'x' || spec == 'X' || spec == 'p') ? 16 : (spec == 'i' ? 0 : 10));
            bool hexPrefixOnly = false;
            if (base == 0 || base == 16) {
                if (tlen < maxTok && c == '0') {
                    tok[tlen++] = static_cast<char>(c);
                    c = nextCh();
                    if (tlen < maxTok && (c == 'x' || c == 'X')) {
                        tok[tlen++] = static_cast<char>(c);
                        c = nextCh();
                        base = 16;
                        hexPrefixOnly = true; // Cleared once a hex digit is read.
                    } else if (base == 0) {
                        base = 8;
                    }
                } else if (base == 0) {
                    base = 10;
                }
            }
            while (tlen < maxTok && c >= 0 && digitValue(static_cast<char>(c), base) >= 0) {
                tok[tlen++] = static_cast<char>(c);
                c = nextCh();
                hexPrefixOnly = false;
            }
            if (hexPrefixOnly) {
                // "0x" with no hex digits: matching failure, chars stay consumed.
                pushCh(c);
                va_end(args);
                return assigned;
            }
            pushCh(c);
            tok[tlen] = '\0';
            if (tlen == 0U || (tlen == 1U && (tok[0] == '+' || tok[0] == '-'))) {
                va_end(args);
                return assigned;
            }
            char* endp = nullptr;
            int dummyErr = 0;
            if (spec == 'd' || spec == 'i') {
                const int64_t v = strToLL(tok, &endp, base, dummyErr);
                if (endp == tok || *endp != '\0') {
                    va_end(args);
                    return assigned;
                }
                if (!suppress) {
                    detail::storeSignedScanf(va_arg(args, void*), lenMod, v);
                    ++assigned;
                }
            } else {
                const uint64_t v = strToULL(tok, &endp, base, dummyErr);
                if (endp == tok) {
                    va_end(args);
                    return assigned;
                }
                if (!suppress) {
                    if (spec == 'p')
                        *va_arg(args, void**) = reinterpret_cast<void*>(static_cast<uintptr_t>(v));
                    else
                        detail::storeUnsignedScanf(va_arg(args, void*), lenMod, v);
                    ++assigned;
                }
            }
            continue;
        }

        if (spec == 'f' || spec == 'F' || spec == 'e' || spec == 'E' || spec == 'g' || spec == 'G') {
            char tok[512] { };
            const size_t maxTok = (width == 0U || width >= sizeof(tok)) ? (sizeof(tok) - 1U) : width;
            size_t tlen = 0U;
            c = nextCh();
            if (tlen < maxTok && (c == '+' || c == '-')) {
                tok[tlen++] = static_cast<char>(c);
                c = nextCh();
            }
            bool hexMode = false;
            bool specialTok = false;
            // inf / infinity / nan(...) forms
            if (tlen < maxTok && (c == 'i' || c == 'I' || c == 'n' || c == 'N')) {
                specialTok = true;
                const char lc = static_cast<char>((c | 0x20));
                if (lc == 'i') {
                    tok[tlen++] = static_cast<char>(c);
                    c = nextCh();
                    if (tlen < maxTok && (c == 'n' || c == 'N')) {
                        tok[tlen++] = static_cast<char>(c);
                        c = nextCh();
                        if (tlen < maxTok && (c == 'f' || c == 'F')) {
                            tok[tlen++] = static_cast<char>(c);
                            c = nextCh();
                            const char* inity = "inity";
                            for (int i = 0; i < 5; ++i) {
                                if (tlen < maxTok && (c == inity[i] || c == (inity[i] - 'a' + 'A'))) {
                                    tok[tlen++] = static_cast<char>(c);
                                    c = nextCh();
                                } else {
                                    break;
                                }
                            }
                        }
                    }
                } else {
                    // nan
                    tok[tlen++] = static_cast<char>(c);
                    c = nextCh();
                    if (tlen < maxTok && (c == 'a' || c == 'A')) {
                        tok[tlen++] = static_cast<char>(c);
                        c = nextCh();
                        if (tlen < maxTok && (c == 'n' || c == 'N')) {
                            tok[tlen++] = static_cast<char>(c);
                            c = nextCh();
                            if (c == '(') {
                                tok[tlen++] = static_cast<char>(c);
                                c = nextCh();
                                while (tlen < maxTok && c >= 0 && (isAlnum(c) || c == '_')) {
                                    tok[tlen++] = static_cast<char>(c);
                                    c = nextCh();
                                }
                                if (c == ')') {
                                    tok[tlen++] = static_cast<char>(c);
                                    c = nextCh();
                                }
                            }
                        }
                    }
                }
            } else if (tlen < maxTok && c == '0') {
                // Possible hexadecimal float: 0x<hdigits>[.<hdigits>][p<exp>]
                tok[tlen++] = '0';
                c = nextCh();
                // The leading zero already counts as a mantissa digit.
                if (tlen < maxTok && (c == 'x' || c == 'X')) {
                    hexMode = true;
                    tok[tlen++] = static_cast<char>(c);
                    c = nextCh();
                    size_t hexDigits = 0U;
                    while (tlen < maxTok && c >= 0 && isXdigit(c)) {
                        tok[tlen++] = static_cast<char>(c);
                        c = nextCh();
                        ++hexDigits;
                    }
                    if (tlen < maxTok && c == '.') {
                        tok[tlen++] = '.';
                        c = nextCh();
                        while (tlen < maxTok && c >= 0 && isXdigit(c)) {
                            tok[tlen++] = static_cast<char>(c);
                            c = nextCh();
                            ++hexDigits;
                        }
                    }
                    if (hexDigits != 0U && tlen < maxTok && (c == 'p' || c == 'P')) {
                        tok[tlen++] = static_cast<char>(c);
                        c = nextCh();
                        if (tlen < maxTok && (c == '+' || c == '-')) {
                            tok[tlen++] = static_cast<char>(c);
                            c = nextCh();
                        }
                        while (tlen < maxTok && c >= 0 && isDigit(c)) {
                            tok[tlen++] = static_cast<char>(c);
                            c = nextCh();
                        }
                    }
                }
            }
            if (!hexMode && !specialTok && !(tlen >= 2U && tok[1] == 'x' && tok[0] == '0')) {
                // Decimal: digits [. digits] [e exp]
                bool anyDigit = false;
                while (tlen < maxTok && c >= 0 && isDigit(c)) {
                    tok[tlen++] = static_cast<char>(c);
                    c = nextCh();
                    anyDigit = true;
                }
                if (tlen < maxTok && c == '.') {
                    tok[tlen++] = '.';
                    c = nextCh();
                    while (tlen < maxTok && c >= 0 && isDigit(c)) {
                        tok[tlen++] = static_cast<char>(c);
                        c = nextCh();
                        anyDigit = true;
                    }
                }
                const bool sawZero = (tlen >= 1U && tok[0] == '0');
                if (!anyDigit && !sawZero) {
                    pushCh(c);
                    va_end(args);
                    return assigned;
                }
                if (tlen < maxTok && (c == 'e' || c == 'E')) {
                    tok[tlen++] = static_cast<char>(c);
                    c = nextCh();
                    if (tlen < maxTok && (c == '+' || c == '-')) {
                        tok[tlen++] = static_cast<char>(c);
                        c = nextCh();
                    }
                    while (tlen < maxTok && c >= 0 && isDigit(c)) {
                        tok[tlen++] = static_cast<char>(c);
                        c = nextCh();
                    }
                }
            }
            pushCh(c);
            tok[tlen] = '\0';
            char* endp = nullptr;
            int dummyErr = 0;
            const double d = strToDouble(tok, &endp, dummyErr);
            // The whole token must be consumed, else this is a matching failure.
            if (endp != tok + tlen) {
                va_end(args);
                return assigned;
            }
            if (!suppress) {
                if (lenMod == LengthMod::LongDouble)
                    *va_arg(args, long double*) = static_cast<long double>(d);
                else if (lenMod == LengthMod::Long)
                    *va_arg(args, double*) = d;
                else
                    *va_arg(args, float*) = static_cast<float>(d);
                ++assigned;
            }
            continue;
        }

        va_end(args);
        return assigned;
    }

    va_end(args);
    return assigned;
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
inline int parseScanf(GetFn&& getc, UngetFn&& ungetc, AllocFn&& alloc, const char* fmt,
    va_list ap) noexcept
{
    return parseScanf(getc, ungetc, alloc, [](void*) noexcept { }, fmt, ap);
}

} // namespace victorios::libc
