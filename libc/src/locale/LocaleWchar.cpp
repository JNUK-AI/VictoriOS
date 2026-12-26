#include "victorios/libc/LocaleOps.hpp"
#include "victorios/libc/PrintfScanf.hpp"
#include "victorios/libc/Runtime.hpp"
#include "victorios/libc/StdioCore.hpp"

#include <errno.h>
#include <langinfo.h>
#include <libintl.h>
#include <limits.h>
#include <locale.h>
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>
#include <wctype.h>

#pragma GCC visibility push(hidden)
/// @brief Internal locale state helpers shared across locale translation units.
namespace victorios::libc::locale_internal {

/// @brief Internal locale object state backing locale handles and global locale.
struct LocaleObject {
    /// @brief Active encoding mode.
    victorios::libc::LocaleMode mode { victorios::libc::LocaleMode::PosixC };
    /// @brief Canonical locale name buffer.
    char name[32] { "C" };
};

/// @brief Return the effective locale object for the calling thread.
const LocaleObject& activeLocale() noexcept;

/// @brief Return the active encoding mode for an explicit or thread locale.
victorios::libc::LocaleMode modeForLocale(locale_t locale) noexcept;

/// @brief Check whether a named locale object selects UTF-8 encoding.
bool isUtf8LocaleObject(const LocaleObject& loc) noexcept;

} // namespace victorios::libc::locale_internal
#pragma GCC visibility pop

extern "C" {

/// @brief Find the first occurrence of a wide substring.
/// @satisfies POSIX-2024-STR-001-26
extern "C" wchar_t* wcsstr(const wchar_t* haystack, const wchar_t* needle)
{
    if (haystack == nullptr || needle == nullptr)
        return nullptr;
    if (*needle == L'\0')
        return __builtin_bit_cast(wchar_t*, haystack);
    for (const wchar_t* h = haystack; *h != L'\0'; ++h) {
        size_t i = 0U;
        while (needle[i] != L'\0' && h[i] == needle[i])
            ++i;
        if (needle[i] == L'\0')
            return __builtin_bit_cast(wchar_t*, h);
    }
    return nullptr;
}

/// @brief Convert a wide string to `long`.
/// @satisfies POSIX-2024-STR-001-26
extern "C" long wcstol(const wchar_t* nptr, wchar_t** endptr, int base)
{
    char buf[64] {};
    size_t i = 0U;
    if (nptr != nullptr) {
        while (nptr[i] != L'\0' && i + 1U < sizeof(buf)) {
            buf[i] = static_cast<char>(nptr[i] & 0x7FU);
            ++i;
        }
    }
    buf[i]       = '\0';
    char* end    = nullptr;
    const long v = strtol(buf, &end, base);
    if (endptr != nullptr && nptr != nullptr)
        *endptr = __builtin_bit_cast(wchar_t*, nptr + (end - buf));
    return v;
}

/// @brief Convert a wide string to `long long`.
/// @satisfies POSIX-2024-STR-001-26
extern "C" long long wcstoll(const wchar_t* nptr, wchar_t** endptr, int base)
{
    char buf[64] {};
    size_t i = 0U;
    if (nptr != nullptr) {
        while (nptr[i] != L'\0' && i + 1U < sizeof(buf)) {
            buf[i] = static_cast<char>(nptr[i] & 0x7FU);
            ++i;
        }
    }
    buf[i]            = '\0';
    char* end         = nullptr;
    const long long v = strtoll(buf, &end, base);
    if (endptr != nullptr && nptr != nullptr)
        *endptr = __builtin_bit_cast(wchar_t*, nptr + (end - buf));
    return v;
}

/// @brief Convert a wide string to `unsigned long`.
/// @satisfies POSIX-2024-STR-001-26
extern "C" unsigned long wcstoul(const wchar_t* nptr, wchar_t** endptr, int base)
{
    char buf[64] {};
    size_t i = 0U;
    if (nptr != nullptr) {
        while (nptr[i] != L'\0' && i + 1U < sizeof(buf)) {
            buf[i] = static_cast<char>(nptr[i] & 0x7FU);
            ++i;
        }
    }
    buf[i]                = '\0';
    char* end             = nullptr;
    const unsigned long v = strtoul(buf, &end, base);
    if (endptr != nullptr && nptr != nullptr)
        *endptr = __builtin_bit_cast(wchar_t*, nptr + (end - buf));
    return v;
}

/// @brief Convert a wide string to `unsigned long long`.
/// @satisfies POSIX-2024-STR-001-26
extern "C" unsigned long long wcstoull(const wchar_t* nptr, wchar_t** endptr, int base)
{
    char buf[64] {};
    size_t i = 0U;
    if (nptr != nullptr) {
        while (nptr[i] != L'\0' && i + 1U < sizeof(buf)) {
            buf[i] = static_cast<char>(nptr[i] & 0x7FU);
            ++i;
        }
    }
    buf[i]                     = '\0';
    char* end                  = nullptr;
    const unsigned long long v = strtoull(buf, &end, base);
    if (endptr != nullptr && nptr != nullptr)
        *endptr = __builtin_bit_cast(wchar_t*, nptr + (end - buf));
    return v;
}

/// @brief Convert a wide string to `double`.
/// @satisfies POSIX-2024-STR-001-26
extern "C" double wcstod(const wchar_t* nptr, wchar_t** endptr)
{
    char buf[64] {};
    size_t i = 0U;
    if (nptr != nullptr) {
        while (nptr[i] != L'\0' && i + 1U < sizeof(buf)) {
            buf[i] = static_cast<char>(nptr[i] & 0x7FU);
            ++i;
        }
    }
    buf[i]         = '\0';
    char* end      = nullptr;
    const double v = strtod(buf, &end);
    if (endptr != nullptr && nptr != nullptr)
        *endptr = __builtin_bit_cast(wchar_t*, nptr + (end - buf));
    return v;
}

/// @brief Convert a wide string to `float`.
/// @satisfies POSIX-2024-STR-001-26
extern "C" float wcstof(const wchar_t* nptr, wchar_t** endptr)
{
    return static_cast<float>(wcstod(nptr, endptr));
}

/// @brief Convert a wide string to `long double`.
/// @satisfies POSIX-2024-STR-001-26
extern "C" long double wcstold(const wchar_t* nptr, wchar_t** endptr)
{
    return static_cast<long double>(wcstod(nptr, endptr));
}

/// @brief Compare at most `n` wide characters from `lhs` and `rhs`.
/// @satisfies POSIX-2024-STR-001-26
int wcsncmp(const wchar_t* lhs, const wchar_t* rhs, size_t n)
{
    return victorios::libc::wcsNCmp(lhs, rhs, n);
}

/// @brief Copy null-terminated wide string `src` into `dst`.
/// @satisfies POSIX-2024-STR-001-26
wchar_t* wcscpy(wchar_t* dst, const wchar_t* src)
{
    return victorios::libc::wcsCpy(dst, src);
}

/// @brief Copy up to `n` wide characters from `src` into `dst`.
/// @satisfies POSIX-2024-STR-001-59
wchar_t* wcsncpy(wchar_t* dst, const wchar_t* src, size_t n)
{
    return victorios::libc::wcsNCpy(dst, src, n);
}

/// @brief Copy wide string `src` into `dst` and return pointer to terminating `NUL`.
/// @satisfies POSIX-2024-STR-001-59
wchar_t* wcpcpy(wchar_t* dst, const wchar_t* src)
{
    const size_t len = victorios::libc::wcsLen(src);
    (void)victorios::libc::wcsCpy(dst, src);
    return dst + len;
}

/// @brief Copy up to `n` wide characters from `src` and return pointer to `NUL` or `dst + n`.
/// @satisfies POSIX-2024-STR-001-59
wchar_t* wcpncpy(wchar_t* dst, const wchar_t* src, size_t n)
{
    size_t i = 0U;
    for (; i < n && src[i] != L'\0'; ++i)
        dst[i] = src[i];
    wchar_t* nulPos = dst + i;
    for (; i < n; ++i)
        dst[i] = L'\0';
    return nulPos;
}

/// @brief Duplicate wide string `s` onto the heap.
/// @satisfies POSIX-2024-STR-001-59
wchar_t* wcsdup(const wchar_t* s)
{
    if (s == nullptr)
        return nullptr;
    const size_t len = victorios::libc::wcsLen(s);
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    auto* copy = static_cast<wchar_t*>(malloc((len + 1U) * sizeof(wchar_t)));
    if (copy == nullptr) {
        errno = ENOMEM;
        return nullptr;
    }
    return victorios::libc::wMemCpy(copy, s, len + 1U);
}

/// @brief Copy wide string `src` into `dst` of total capacity `size` with guaranteed `NUL`.
/// @satisfies POSIX-2024-STR-001-59
size_t wcslcpy(wchar_t* dst, const wchar_t* src, size_t size)
{
    const size_t srcLen = victorios::libc::wcsLen(src);
    if (size > 0U && dst != nullptr) {
        const size_t copyLen = srcLen >= size ? (size - 1U) : srcLen;
        (void)victorios::libc::wMemCpy(dst, src, copyLen);
        dst[copyLen] = L'\0';
    }
    return srcLen;
}

/// @brief Append wide string `src` to `dst` of total capacity `size` with guaranteed `NUL`.
/// @satisfies POSIX-2024-STR-001-59
size_t wcslcat(wchar_t* dst, const wchar_t* src, size_t size)
{
    const size_t dstLen = victorios::libc::wcsNLen(dst, size);
    const size_t srcLen = victorios::libc::wcsLen(src);
    if (dstLen == size)
        return size + srcLen;
    (void)wcslcpy(dst + dstLen, src, size - dstLen);
    return dstLen + srcLen;
}

/// @brief Locate first occurrence of wide character `wc` in `s`.
/// @satisfies POSIX-2024-STR-001-59
wchar_t* wcschr(const wchar_t* s, wchar_t wc)
{
    return __builtin_bit_cast(wchar_t*, victorios::libc::wcsChr(s, wc));
}

/// @brief Locate last occurrence of wide character `wc` in `s`.
/// @satisfies POSIX-2024-STR-001-59
wchar_t* wcsrchr(const wchar_t* s, wchar_t wc)
{
    return __builtin_bit_cast(wchar_t*, victorios::libc::wcsRChr(s, wc));
}

/// @brief Compare `n` wide characters in buffers `lhs` and `rhs`.
/// @satisfies POSIX-2024-STR-001-59
int wmemcmp(const wchar_t* lhs, const wchar_t* rhs, size_t n)
{
    return victorios::libc::wMemCmp(lhs, rhs, n);
}

/// @brief Copy `n` non-overlapping wide characters from `src` to `dst`.
/// @satisfies POSIX-2024-STR-001-59
wchar_t* wmemcpy(wchar_t* dst, const wchar_t* src, size_t n)
{
    return victorios::libc::wMemCpy(dst, src, n);
}

/// @brief Copy `n` potentially overlapping wide characters from `src` to `dst`.
/// @satisfies POSIX-2024-STR-001-60
wchar_t* wmemmove(wchar_t* dst, const wchar_t* src, size_t n)
{
    return victorios::libc::wMemMove(dst, src, n);
}

/// @brief Fill `n` wide characters at `dst` with `wc`.
/// @satisfies POSIX-2024-STR-001-60
wchar_t* wmemset(wchar_t* dst, wchar_t wc, size_t n)
{
    return victorios::libc::wMemSet(dst, wc, n);
}

/// @brief Search `n` wide characters at `s` for `wc`.
/// @satisfies POSIX-2024-STR-001-60
wchar_t* wmemchr(const wchar_t* s, wchar_t wc, size_t n)
{
    return __builtin_bit_cast(wchar_t*, victorios::libc::wMemChr(s, wc, n));
}

/// @brief Format wide string output into `wcs` using variadic argument list `ap`.
/// @satisfies POSIX-2024-STR-001-60
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
int vswprintf(wchar_t* wcs, size_t maxlen, const wchar_t* format, va_list ap)
{
    if (wcs == nullptr || format == nullptr || maxlen == 0U)
        return -1;
    wchar_t wout[4096];
    size_t wlen = 0U;
    auto emit   = [&](wchar_t wc) {
        if (wlen < 4095U)
            wout[wlen++] = wc;
    };
    const int n = victorios::libc::formatWPrintf(emit, format, ap);
    if (n < 0 || wlen >= 4095U)
        return -1;
    if (static_cast<size_t>(n) >= maxlen) {
        // Truncation: write what fits, NUL-terminate, and return -1.
        for (size_t i = 0U; i < maxlen - 1U; ++i)
            wcs[i] = wout[i];
        wcs[maxlen - 1U] = L'\0';
        return -1;
    }
    for (size_t i = 0U; i < wlen; ++i)
        wcs[i] = wout[i];
    wcs[wlen] = L'\0';
    return n;
}

/// @brief Format wide string output into `wcs`.
/// @satisfies POSIX-2024-STR-001-60
int swprintf(wchar_t* wcs, size_t maxlen, const wchar_t* format, ...)
{
    // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
    va_list ap;
    va_start(ap, format);
    const int rc = vswprintf(wcs, maxlen, format, ap);
    va_end(ap);
    return rc;
}

/// @brief Format broken-down time `tm` into wide buffer `wcs`.
/// @satisfies POSIX-2024-STR-001-60
size_t wcsftime(wchar_t* wcs, size_t maxsize, const wchar_t* format, const struct tm* timeptr)
{
    if (wcs == nullptr || format == nullptr || timeptr == nullptr || maxsize == 0U)
        return 0U;
    char narrowFmt[128] {};
    const wchar_t* fmtCursor = format;
    if (wcsrtombs(narrowFmt, &fmtCursor, sizeof(narrowFmt) - 1U, nullptr) == static_cast<size_t>(-1))
        return 0U;
    char narrowOut[256] {};
    if (strftime(narrowOut, sizeof(narrowOut), narrowFmt, timeptr) == 0U)
        return 0U;
    const char* outCursor = narrowOut;
    const size_t wLen     = mbsrtowcs(wcs, &outCursor, maxsize, nullptr);
    return wLen == static_cast<size_t>(-1) ? 0U : wLen;
}

/// @brief Forward declaration for narrow string scanning.
/// @satisfies POSIX-2024-STR-001-62
extern "C" int vsscanf(const char* str, const char* format, va_list ap);

/// @brief Wide string scanf: convert input and format to narrow, then parse.
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
int vswscanf(const wchar_t* s, const wchar_t* format, va_list ap);

/// @brief Lazy wide-to-narrow byte feeder used by `vfwscanf`.
/// @satisfies POSIX-2024-STR-001-60
struct WideScanFeeder {
    /// @brief Source wide stream.
    FILE* stream { nullptr };
    /// @brief Single pushed-back byte, or `-1`.
    int pushedByte { -1 };
    /// @brief True when `pendingWc` awaits encoding into `byteBuf`.
    bool hasPending { false };
    /// @brief Buffered wide character awaiting encoding.
    wchar_t pendingWc { 0 };
    /// @brief Narrow multibyte buffer for the current wide character.
    char byteBuf[8] {};
    /// @brief Valid byte count in `byteBuf`.
    size_t byteLen { 0U };
    /// @brief Current read position inside `byteBuf`.
    size_t bytePos { 0U };

    /// @brief Read the next narrow byte from `stream`, converting wide characters lazily. @return Result.
    int nextByte() noexcept
    {
        while (bytePos >= byteLen) {
            if (hasPending) {
                const wchar_t wc = pendingWc;
                hasPending       = false;
                mbstate_t st {};
                const size_t r = wcrtomb(byteBuf, wc, &st);
                if (r == static_cast<size_t>(-1) || r == 0U) {
                    byteBuf[0] = static_cast<char>(wc & 0xFFU);
                    byteLen    = 1U;
                } else {
                    byteLen = r;
                }
                bytePos = 0U;
                continue;
            }
            const wint_t wc = fgetwc(stream);
            if (wc == WEOF)
                return -1;
            pendingWc  = static_cast<wchar_t>(wc);
            hasPending = true;
        }
        return static_cast<uint8_t>(byteBuf[bytePos++]);
    }

    /// @brief Fetch one byte, returning `pushedByte` first when set. @return Result.
    int getc() noexcept
    {
        if (pushedByte != -1) {
            const int b = pushedByte;
            pushedByte  = -1;
            return b;
        }
        return nextByte();
    }

    /// @brief Push back any unread byte or pending wide character to `stream`.
    void pushBackRemainder() noexcept
    {
        if (pushedByte != -1)
            ungetwc(static_cast<wint_t>(static_cast<uint8_t>(pushedByte)), stream);
        if (hasPending)
            ungetwc(static_cast<wint_t>(pendingWc), stream);
    }
};

/// @brief Wide stream scanf: convert the wide format to narrow and feed the
/// stream lazily as narrow bytes, pushing back any unconsumed wide character.
/// @satisfies POSIX-2024-STR-001-60
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
int vfwscanf(FILE* stream, const wchar_t* format, va_list ap)
{
    if (stream == nullptr || format == nullptr)
        return -1;
    char narrowFmt[512];
    const wchar_t* fmtCursor = format;
    if (wcsrtombs(narrowFmt, &fmtCursor, sizeof(narrowFmt) - 1U, nullptr) == static_cast<size_t>(-1))
        return -1;
    narrowFmt[strlen(narrowFmt)] = '\0';

    WideScanFeeder feeder {};
    feeder.stream = stream;
    const int rc  = victorios::libc::parseScanf(
        victorios::libc::makeScanfIo([&]() -> int { return feeder.getc(); }, [&](int b) { feeder.pushedByte = b; },
            // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
            [](size_t bytes) -> void* { return malloc(bytes); }, [](void* p) { free(p); }),
        narrowFmt, ap);
    feeder.pushBackRemainder();
    return rc;
}

/// @brief Wide stream scanf.
/// @satisfies POSIX-2024-STR-001-60
int fwscanf(FILE* stream, const wchar_t* format, ...)
{
    // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
    va_list ap;
    va_start(ap, format);
    const int rc = vfwscanf(stream, format, ap);
    va_end(ap);
    return rc;
}

/// @brief Wide string scanf: convert input and format to narrow, then parse.
/// @satisfies POSIX-2024-STR-001-61
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
int vswscanf(const wchar_t* s, const wchar_t* format, va_list ap)
{
    if (s == nullptr || format == nullptr)
        return -1;
    char narrowIn[8192];
    char narrowFmt[512];
    const wchar_t* inCursor = s;
    if (wcsrtombs(narrowIn, &inCursor, sizeof(narrowIn) - 1U, nullptr) == static_cast<size_t>(-1))
        return -1;
    narrowIn[strlen(narrowIn)] = '\0';
    const wchar_t* fmtCursor   = format;
    if (wcsrtombs(narrowFmt, &fmtCursor, sizeof(narrowFmt) - 1U, nullptr) == static_cast<size_t>(-1))
        return -1;
    narrowFmt[strlen(narrowFmt)] = '\0';
    return vsscanf(narrowIn, narrowFmt, ap);
}

/// @brief Wide string scanf.
/// @satisfies POSIX-2024-STR-001-61
int swscanf(const wchar_t* s, const wchar_t* format, ...)
{
    // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
    va_list ap;
    va_start(ap, format);
    const int rc = vswscanf(s, format, ap);
    va_end(ap);
    return rc;
}

/// @brief Wide stdin scanf.
/// @satisfies POSIX-2024-STR-001-61
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
int vwscanf(const wchar_t* format, va_list ap)
{
    return vfwscanf(stdin, format, ap);
}

/// @brief Wide stdin scanf.
/// @satisfies POSIX-2024-STR-001-61
int wscanf(const wchar_t* format, ...)
{
    // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
    va_list ap;
    va_start(ap, format);
    const int rc = vwscanf(format, ap);
    va_end(ap);
    return rc;
}

/// @brief Determine expected UTF-8 sequence length for a non-ASCII leading byte.
/// @satisfies POSIX-2024-STR-001-61
static uint8_t utf8LeadSequenceLen(unsigned char b) noexcept
{
    if (b >= 0xC2U && b <= 0xDFU)
        return 2U;
    if (b >= 0xE0U && b <= 0xEFU)
        return 3U;
    if (b >= 0xF0U && b <= 0xF4U)
        return 4U;
    return 0U;
}

/// @brief Assemble and validate a decoded UTF-8 code point from `s->mbBuf`.
/// @satisfies POSIX-2024-STR-001-61
static wint_t finishUtf8StreamSeq(victorios::libc::FileStream* s) noexcept
{
    const unsigned char lead = s->mbBuf[0];
    uint32_t cp              = 0U;
    if (s->mbNeed == 2U)
        cp = (static_cast<uint32_t>(lead & 0x1FU) << 6U) | (s->mbBuf[1] & 0x3FU);
    else if (s->mbNeed == 3U)
        cp = (static_cast<uint32_t>(lead & 0x0FU) << 12U) | (static_cast<uint32_t>(s->mbBuf[1] & 0x3FU) << 6U)
            | (s->mbBuf[2] & 0x3FU);
    else
        cp = (static_cast<uint32_t>(lead & 0x07U) << 18U) | (static_cast<uint32_t>(s->mbBuf[1] & 0x3FU) << 12U)
            | (static_cast<uint32_t>(s->mbBuf[2] & 0x3FU) << 6U) | (s->mbBuf[3] & 0x3FU);
    const uint32_t minCp = s->mbNeed == 2U ? 0x80U : (s->mbNeed == 3U ? 0x800U : 0x10000U);
    s->mbHave            = 0U;
    s->mbNeed            = 0U;
    if (cp < minCp || (cp >= 0xD800U && cp <= 0xDFFFU) || cp > 0x10FFFFU) {
        errno    = EILSEQ;
        s->error = true;
        return WEOF;
    }
    return static_cast<wint_t>(cp);
}

/// @brief Read remaining UTF-8 continuation bytes into `s->mbBuf`.
/// @satisfies POSIX-2024-STR-001-61
static bool readUtf8Continuations(FILE* stream, victorios::libc::FileStream* s) noexcept
{
    while (s->mbHave < s->mbNeed) {
        const int c = fgetc(stream);
        if (c == EOF) {
            s->mbHave = 0U;
            s->mbNeed = 0U;
            return false;
        }
        const unsigned char b = static_cast<unsigned char>(c);
        if (b < 0x80U || b > 0xBFU) {
            errno     = EILSEQ;
            s->error  = true;
            s->mbHave = 0U;
            s->mbNeed = 0U;
            return false;
        }
        s->mbBuf[s->mbHave++] = b;
    }
    return true;
}

/// @brief Read a wide character from a stream.
/// @satisfies POSIX-2024-STR-001-61
wint_t fgetwc(FILE* stream)
{
    if (stream == nullptr)
        return WEOF;
    auto* s = static_cast<victorios::libc::FileStream*>(__victorios_file_stream(stream));
    if (s == nullptr)
        return WEOF;
    if (MB_CUR_MAX <= 1U) {
        const int c = fgetc(stream);
        return c == EOF ? WEOF : static_cast<wint_t>(c);
    }
    if (s->mbHave == 0U) {
        const int c = fgetc(stream);
        if (c == EOF)
            return WEOF;
        const unsigned char b = static_cast<unsigned char>(c);
        if (b < 0x80U)
            return static_cast<wint_t>(b);
        const uint8_t need = utf8LeadSequenceLen(b);
        if (need == 0U) {
            errno    = EILSEQ;
            s->error = true;
            return WEOF;
        }
        s->mbBuf[0] = b;
        s->mbHave   = 1U;
        s->mbNeed   = need;
    }
    if (!readUtf8Continuations(stream, s))
        return WEOF;
    return finishUtf8StreamSeq(s);
}

/// @brief Read a wide character from a stream.
/// @satisfies POSIX-2024-STR-001-61
wint_t getwc(FILE* stream)
{
    return fgetwc(stream);
}

/// @brief Read a wide character from stdin.
/// @satisfies POSIX-2024-STR-001-61
wint_t getwchar(void)
{
    return fgetwc(stdin);
}

/// @brief Push a wide character back onto a stream.
/// @satisfies POSIX-2024-STR-001-62
wint_t ungetwc(wint_t wc, FILE* stream)
{
    if (stream == nullptr || wc == WEOF)
        return WEOF;
    return ungetc(static_cast<int>(wc), stream) == EOF ? WEOF : wc;
}

} // extern "C"
