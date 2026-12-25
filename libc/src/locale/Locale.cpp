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

namespace {

/// @brief Internal locale object state backing `locale_t` and global locale.
struct LocaleObject {
    /// @brief Active encoding mode (`PosixC` or `Utf8`).
    victorios::libc::LocaleMode mode { victorios::libc::LocaleMode::PosixC };
    /// @brief Canonical locale name buffer.
    char name[32] { "C" };
};

/// @brief Global process locale object initialised to `"C"`.
LocaleObject g_globalLocale { };

/// @brief Return calling thread `ThreadControlBlock` pointer via `%fs:0`.
/// @return Active `ThreadControlBlock` pointer, or `nullptr`.
victorios::libc::ThreadControlBlock* currentLocaleTcb() noexcept
{
    victorios::libc::ThreadControlBlock* tcb = nullptr;
    asm volatile("mov %%fs:0, %0" : "=r"(tcb));
    return tcb;
}

/// @brief Return calling thread `LocaleObject` pointer, or `nullptr` for global locale.
/// @return Thread-local `LocaleObject` pointer.
LocaleObject* getThreadLocale() noexcept
{
    auto* tcb = currentLocaleTcb();
    return tcb != nullptr ? static_cast<LocaleObject*>(tcb->threadLocale) : nullptr;
}

/// @brief Store calling thread `LocaleObject` pointer into `TCB`.
/// @param loc Thread-local `LocaleObject` pointer, or `nullptr`.
void setThreadLocale(LocaleObject* loc) noexcept
{
    auto* tcb = currentLocaleTcb();
    if (tcb != nullptr)
        tcb->threadLocale = loc;
}

/// @brief Internal fallback `mbstate_t` used when callers pass `NULL`.
mbstate_t g_defaultMbState { };

/// @brief Static numeric and monetary formatting rules for `C` / `POSIX` / `UTF-8`.
struct lconv g_cLconv = {
    victorios::libc::unconstChar("."),
    victorios::libc::unconstChar(""),
    victorios::libc::unconstChar(""),
    victorios::libc::unconstChar(""),
    victorios::libc::unconstChar(""),
    victorios::libc::unconstChar(""),
    victorios::libc::unconstChar(""),
    victorios::libc::unconstChar(""),
    victorios::libc::unconstChar(""),
    victorios::libc::unconstChar(""),
    CHAR_MAX,
    CHAR_MAX,
    CHAR_MAX,
    CHAR_MAX,
    CHAR_MAX,
    CHAR_MAX,
    CHAR_MAX,
    CHAR_MAX,
    CHAR_MAX,
    CHAR_MAX,
    CHAR_MAX,
    CHAR_MAX,
    CHAR_MAX,
    CHAR_MAX,
};

/// @brief Return the effective `LocaleObject` for the calling thread.
/// @return Active `LocaleObject` reference.
const LocaleObject& activeLocale() noexcept
{
    auto* thr = getThreadLocale();
    return thr != nullptr ? *thr : g_globalLocale;
}

/// @brief Copy `victorios::libc::Utf8State` out of `mbstate_t`.
/// @param ps Input `mbstate_t` pointer.
/// @return Extracted `Utf8State`.
victorios::libc::Utf8State readState(const mbstate_t* ps) noexcept
{
    if (ps == nullptr)
        return victorios::libc::Utf8State { };
    return victorios::libc::Utf8State { ps->__codepoint, ps->__remaining, ps->__expected };
}

/// @brief Write `Utf8State` back into `mbstate_t`.
/// @param ps Output `mbstate_t` pointer.
/// @param st Source `Utf8State`.
void writeState(mbstate_t* ps, const victorios::libc::Utf8State& st) noexcept
{
    if (ps == nullptr)
        return;
    ps->__codepoint = st.codepoint;
    ps->__remaining = st.remaining;
    ps->__expected  = st.expected;
}

/// @brief Wide character property class selector values.
enum : wctype_t {
    kWClassAlnum  = 1U,
    kWClassAlpha  = 2U,
    kWClassBlank  = 3U,
    kWClassCntrl  = 4U,
    kWClassDigit  = 5U,
    kWClassGraph  = 6U,
    kWClassLower  = 7U,
    kWClassPrint  = 8U,
    kWClassPunct  = 9U,
    kWClassSpace  = 10U,
    kWClassUpper  = 11U,
    kWClassXDigit = 12U,
};

/// @brief Wide character case transform selector values.
enum : wctrans_t {
    kWTransLower = 1U,
    kWTransUpper = 2U,
};

/// @brief Copy locale string `src` into fixed buffer `dst`.
/// @param dst Destination buffer.
/// @param cap Capacity of `dst` in bytes.
/// @param src Source null-terminated string.
void copyLocaleName(char* dst, size_t cap, const char* src) noexcept
{
    size_t i = 0U;
    while (i + 1U < cap && src[i] != '\0') {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
}

} // namespace

extern "C" {

/// @brief Return maximum multibyte character byte length for the active locale.
/// @return `1` in `C`/`POSIX` mode, or `4` in `UTF-8` mode.
size_t __victorios_mb_cur_max(void)
{
    return activeLocale().mode == victorios::libc::LocaleMode::Utf8 ? 4U : 1U;
}

/// @brief Query or set the process locale for `category`.
/// @param category Locale category (`LC_*`).
/// @param locale Locale name (`"C"`, `"POSIX"`, `"C.utf8"`, `"en_US.utf8"`, `""`, or `NULL`).
/// @return Active locale name string, or `NULL` when unsupported.
char* setlocale(int category, const char* locale)
{
    if (category < LC_CTYPE || category > LC_ALL)
        return nullptr;
    if (locale == nullptr)
        return g_globalLocale.name;

    const char* target = locale;
    if (target[0] == '\0') {
        target = getenv("LC_ALL");
        if (target == nullptr || target[0] == '\0')
            target = getenv("LANG");
        if (target == nullptr || target[0] == '\0')
            target = "C";
    }

    victorios::libc::LocaleMode parsedMode = victorios::libc::LocaleMode::PosixC;
    const char* canonical                  = victorios::libc::parseLocaleName(target, parsedMode);
    if (canonical == nullptr)
        return nullptr;

    if (category == LC_CTYPE || category == LC_ALL) {
        g_globalLocale.mode = parsedMode;
        copyLocaleName(g_globalLocale.name, sizeof(g_globalLocale.name), canonical);
    }
    return g_globalLocale.name;
}

/// @brief Return numeric and monetary formatting rules for the active locale.
/// @return Pointer to static `struct lconv`.
struct lconv* localeconv(void)
{
    return &g_cLconv;
}

/// @brief Create or update a locale object for categories selected by `category_mask`.
/// @param category_mask Bitwise combination of `LC_*_MASK` flags.
/// @param locale Target locale name string.
/// @param base Existing locale object to copy, or `NULL`.
/// @return New `locale_t` handle, or `NULL` on error.
locale_t newlocale(int category_mask, const char* locale, locale_t base)
{
    if ((category_mask & ~LC_ALL_MASK) != 0 || locale == nullptr) {
        errno = EINVAL;
        return nullptr;
    }
    const char* target               = locale[0] == '\0' ? "C.utf8" : locale;
    victorios::libc::LocaleMode mode = victorios::libc::LocaleMode::PosixC;
    const char* canonical            = victorios::libc::parseLocaleName(target, mode);
    if (canonical == nullptr) {
        errno = ENOENT;
        return nullptr;
    }

    auto* obj = static_cast<LocaleObject*>(base);
    if (obj == nullptr) {
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        obj = static_cast<LocaleObject*>(calloc(1U, sizeof(LocaleObject)));
        if (obj == nullptr) {
            errno = ENOMEM;
            return nullptr;
        }
        obj->mode = victorios::libc::LocaleMode::PosixC;
        copyLocaleName(obj->name, sizeof(obj->name), "C");
    }
    if ((category_mask & LC_CTYPE_MASK) != 0) {
        obj->mode = mode;
        copyLocaleName(obj->name, sizeof(obj->name), canonical);
    }
    return static_cast<locale_t>(obj);
}

/// @brief Duplicate locale object `locobj`.
/// @param locobj Source locale object handle.
/// @return Duplicated `locale_t` handle, or `NULL`.
locale_t duplocale(locale_t locobj)
{
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    auto* copy = static_cast<LocaleObject*>(calloc(1U, sizeof(LocaleObject)));
    if (copy == nullptr) {
        errno = ENOMEM;
        return nullptr;
    }
    if (locobj == LC_GLOBAL_LOCALE || locobj == nullptr) {
        *copy = g_globalLocale;
    } else {
        *copy = *static_cast<const LocaleObject*>(locobj);
    }
    return static_cast<locale_t>(copy);
}

/// @brief Release locale object `locobj` allocated by `newlocale` or `duplocale`.
/// @param locobj Locale handle to free.
void freelocale(locale_t locobj)
{
    if (locobj != nullptr && locobj != LC_GLOBAL_LOCALE)
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        free(locobj);
}

/// @brief Set or query the calling thread active locale object.
/// @param newloc New `locale_t`, `LC_GLOBAL_LOCALE`, or `NULL` to query.
/// @return Previous thread `locale_t` handle.
locale_t uselocale(locale_t newloc)
{
    auto* cur     = getThreadLocale();
    locale_t prev = cur != nullptr ? static_cast<locale_t>(cur) : LC_GLOBAL_LOCALE;
    if (newloc != nullptr) {
        setThreadLocale(newloc == LC_GLOBAL_LOCALE ? nullptr : static_cast<LocaleObject*>(newloc));
    }
    return prev;
}

/// @brief Key-value table entry for `nl_langinfo_l` string items.
struct LangInfoEntry {
    /// @brief `nl_item` selector constant.
    nl_item item;
    /// @brief Static string value for the item.
    const char* value;
};

/// @brief Table of constant `nl_langinfo_l` string items.
static constexpr LangInfoEntry kLangInfoTable[] = {
    { D_T_FMT, "%a %b %e %H:%M:%S %Y" },
    { D_FMT, "%m/%d/%y" },
    { T_FMT, "%H:%M:%S" },
    { T_FMT_AMPM, "%I:%M:%S %p" },
    { AM_STR, "AM" },
    { PM_STR, "PM" },
    { RADIXCHAR, "." },
    { THOUSEP, "" },
    { CRNCYSTR, "" },
    { YESEXPR, "^[yY]" },
    { NOEXPR, "^[nN]" },
};

/// @brief Look up a calendar day or month string for `nl_langinfo_l`.
/// @param item Locale item constant.
/// @return Matching calendar string, or `""` when not a calendar item.
static const char* lookupLangInfoCalendar(nl_item item) noexcept
{
    static const char* const kDays[7]
        = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
    static const char* const kAbDays[7]  = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
    static const char* const kMonths[12] = { "January", "February", "March", "April", "May", "June", "July", "August",
        "September", "October", "November", "December" };
    static const char* const kAbMonths[12]
        = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    if (item >= DAY_1 && item <= DAY_7)
        return kDays[item - DAY_1];
    if (item >= ABDAY_1 && item <= ABDAY_7)
        return kAbDays[item - ABDAY_1];
    if (item >= MON_1 && item <= MON_12)
        return kMonths[item - MON_1];
    if (item >= ABMON_1 && item <= ABMON_12)
        return kAbMonths[item - ABMON_1];
    return "";
}

/// @brief Query locale string property `item` using explicit locale object `locale`.
/// @param item Locale item constant.
/// @param locale Target locale handle.
/// @return Static null-terminated string for `item`.
char* nl_langinfo_l(nl_item item, locale_t locale)
{
    const LocaleObject* loc = (locale == nullptr || locale == LC_GLOBAL_LOCALE)
        ? &g_globalLocale
        : static_cast<const LocaleObject*>(locale);
    if (item == CODESET)
        return victorios::libc::unconstChar(
            loc->mode == victorios::libc::LocaleMode::Utf8 ? "UTF-8" : "ANSI_X3.4-1968");
    for (const LangInfoEntry& entry : kLangInfoTable) {
        if (entry.item == item)
            return victorios::libc::unconstChar(entry.value);
    }
    return victorios::libc::unconstChar(lookupLangInfoCalendar(item));
}

/// @brief Query locale string property `item` for the current locale.
/// @param item Locale item constant (`CODESET` or `D_FMT`).
/// @return Static null-terminated string for `item`.
char* nl_langinfo(nl_item item)
{
    auto* thr          = getThreadLocale();
    const locale_t cur = thr != nullptr ? static_cast<locale_t>(thr) : LC_GLOBAL_LOCALE;
    return nl_langinfo_l(item, cur);
}

/// @brief Test whether conversion state `ps` is in initial shift state.
/// @param ps Conversion state pointer, or `NULL`.
/// @return Non-zero when in initial state, or `0`.
int mbsinit(const mbstate_t* ps)
{
    return (ps == nullptr || ps->__remaining == 0U) ? 1 : 0;
}

/// @brief Decode one multibyte character from `s` into `pwc`.
/// @param pwc Output wide character pointer, or `NULL`.
/// @param s Input byte pointer, or `NULL` to reset `ps`.
/// @param n Maximum input bytes to inspect.
/// @param ps Shift state pointer, or `NULL`.
/// @return `0` for `NUL`, `1..4` bytes consumed, `(size_t)-2` incomplete, or `(size_t)-1` error.
size_t mbrtowc(wchar_t* pwc, const char* s, size_t n, mbstate_t* ps)
{
    mbstate_t* statePtr = ps != nullptr ? ps : &g_defaultMbState;
    auto st             = readState(statePtr);
    uint32_t cp         = 0U;
    const bool utf8Mode = activeLocale().mode == victorios::libc::LocaleMode::Utf8;
    const size_t rc     = victorios::libc::utf8DecodeStep(cp, s, n, st, utf8Mode);
    writeState(statePtr, st);
    if (rc == static_cast<size_t>(-1)) {
        errno = EILSEQ;
        return rc;
    }
    if (rc != static_cast<size_t>(-2) && pwc != nullptr && s != nullptr)
        *pwc = static_cast<wchar_t>(cp);
    return rc;
}

/// @brief Encode wide character `wc` into multibyte buffer `s`.
/// @param s Output buffer (at least `MB_CUR_MAX` bytes), or `NULL` to reset `ps`.
/// @param wc Wide character to encode.
/// @param ps Shift state pointer, or `NULL`.
/// @return Byte count written, or `(size_t)-1` on invalid code point.
size_t wcrtomb(char* s, wchar_t wc, mbstate_t* ps)
{
    mbstate_t* statePtr = ps != nullptr ? ps : &g_defaultMbState;
    *statePtr           = mbstate_t { };
    if (s == nullptr)
        return 1U;
    const bool utf8Mode = activeLocale().mode == victorios::libc::LocaleMode::Utf8;
    const size_t rc     = victorios::libc::utf8Encode(s, static_cast<uint32_t>(wc), utf8Mode);
    if (rc == static_cast<size_t>(-1))
        errno = EILSEQ;
    return rc;
}

/// @brief Inspect length in bytes of the next multibyte character in `s`.
/// @param s Input byte pointer.
/// @param n Maximum input bytes to inspect.
/// @param ps Shift state pointer, or `NULL`.
/// @return `0` for `NUL`, `1..4` bytes, `(size_t)-2` incomplete, or `(size_t)-1` error.
size_t mbrlen(const char* s, size_t n, mbstate_t* ps)
{
    static mbstate_t s_mbrlenState { };
    return mbrtowc(nullptr, s, n, ps != nullptr ? ps : &s_mbrlenState);
}

/// @brief Inspect byte length of the multibyte character at `s`.
/// @param s Input multibyte sequence, or `NULL`.
/// @param n Maximum bytes to inspect.
/// @return Byte count, `0` for `NUL`, or `-1` on encoding error.
int mblen(const char* s, size_t n)
{
    mbstate_t st { };
    if (s == nullptr)
        return 0;
    const size_t rc = mbrtowc(nullptr, s, n, &st);
    if (rc == static_cast<size_t>(-1) || rc == static_cast<size_t>(-2))
        return -1;
    return static_cast<int>(rc);
}

/// @brief Decode one multibyte character from `s` into `pwc`.
/// @param pwc Output wide character pointer, or `NULL`.
/// @param s Input multibyte sequence, or `NULL`.
/// @param n Maximum bytes to inspect.
/// @return Byte count, `0` for `NUL`, or `-1` on encoding error.
int mbtowc(wchar_t* pwc, const char* s, size_t n)
{
    mbstate_t st { };
    if (s == nullptr)
        return 0;
    const size_t rc = mbrtowc(pwc, s, n, &st);
    if (rc == static_cast<size_t>(-1) || rc == static_cast<size_t>(-2))
        return -1;
    return static_cast<int>(rc);
}

/// @brief Encode wide character `wc` into multibyte buffer `s`.
/// @param s Output byte buffer, or `NULL`.
/// @param wc Wide character to encode.
/// @return Byte count written, or `-1` on invalid code point.
int wctomb(char* s, wchar_t wc)
{
    mbstate_t st { };
    if (s == nullptr)
        return 0;
    const size_t rc = wcrtomb(s, wc, &st);
    return rc == static_cast<size_t>(-1) ? -1 : static_cast<int>(rc);
}

/// @brief Convert at most `nms` bytes from `*src` into wide buffer `dst`.
/// @param dst Destination wide buffer, or `NULL` to measure length.
/// @param src Pointer to source string pointer updated on completion.
/// @param nms Maximum source bytes to read.
/// @param len Maximum wide characters written to `dst`.
/// @param ps Shift state pointer, or `NULL`.
/// @return Wide character count written, or `(size_t)-1` on encoding error.
size_t mbsnrtowcs(wchar_t* dst, const char** src, size_t nms, size_t len, mbstate_t* ps)
{
    if (src == nullptr || *src == nullptr)
        return 0U;
    mbstate_t* statePtr = ps != nullptr ? ps : &g_defaultMbState;
    const char* p       = *src;
    size_t written      = 0U;
    size_t bytesLeft    = nms;

    while (bytesLeft > 0U && (dst == nullptr || written < len)) {
        wchar_t wc      = L'\0';
        const size_t rc = mbrtowc(&wc, p, bytesLeft, statePtr);
        if (rc == static_cast<size_t>(-1))
            return static_cast<size_t>(-1);
        if (rc == static_cast<size_t>(-2)) {
            p += bytesLeft;
            break;
        }
        if (dst != nullptr)
            dst[written] = wc;
        if (rc == 0U) {
            p = nullptr;
            break;
        }
        ++written;
        p += rc;
        bytesLeft -= rc;
    }

    if (dst != nullptr)
        *src = p;
    return written;
}

/// @brief Convert multibyte string `*src` into wide buffer `dst`.
/// @param dst Destination wide buffer, or `NULL` to measure length.
/// @param src Pointer to source string pointer updated on completion.
/// @param len Maximum wide characters written to `dst`.
/// @param ps Shift state pointer, or `NULL`.
/// @return Wide character count written, or `(size_t)-1` on encoding error.
size_t mbsrtowcs(wchar_t* dst, const char** src, size_t len, mbstate_t* ps)
{
    return mbsnrtowcs(dst, src, static_cast<size_t>(-1), len, ps);
}

/// @brief Convert multibyte string `src` into wide buffer `dst`.
/// @param dst Destination wide buffer, or `NULL` to measure length.
/// @param src Source null-terminated multibyte string.
/// @param len Maximum wide characters written to `dst`.
/// @return Wide character count written, or `(size_t)-1` on error.
size_t mbstowcs(wchar_t* dst, const char* src, size_t len)
{
    mbstate_t st { };
    const char* cursor = src;
    return mbsrtowcs(dst, &cursor, len, &st);
}

/// @brief Convert at most `nwc` wide characters from `*src` into `dst`.
/// @param dst Destination byte buffer, or `NULL` to measure byte length.
/// @param src Pointer to source wide string pointer updated on completion.
/// @param nwc Maximum wide characters to convert.
/// @param len Maximum bytes written to `dst`.
/// @param ps Shift state pointer, or `NULL`.
/// @return Bytes written excluding `NUL`, or `(size_t)-1` on error.
size_t wcsnrtombs(char* dst, const wchar_t** src, size_t nwc, size_t len, mbstate_t* ps)
{
    if (src == nullptr || *src == nullptr)
        return 0U;
    mbstate_t* statePtr = ps != nullptr ? ps : &g_defaultMbState;
    const wchar_t* p    = *src;
    size_t totalBytes   = 0U;
    char scratch[8] { };

    for (size_t wideLeft = nwc; wideLeft > 0U; --wideLeft, ++p) {
        const wchar_t wc    = *p;
        const size_t nBytes = wcrtomb(scratch, wc, statePtr);
        if (nBytes == static_cast<size_t>(-1))
            return static_cast<size_t>(-1);
        if (wc == L'\0') {
            if (dst != nullptr && totalBytes < len) {
                dst[totalBytes] = '\0';
                *src            = nullptr;
            }
            return totalBytes;
        }
        if (dst != nullptr) {
            if (totalBytes + nBytes > len)
                break;
            memcpy(dst + totalBytes, scratch, nBytes);
        }
        totalBytes += nBytes;
    }

    if (dst != nullptr)
        *src = p;
    return totalBytes;
}

/// @brief Convert wide string `*src` into multibyte buffer `dst`.
/// @param dst Destination byte buffer, or `NULL` to measure byte length.
/// @param src Pointer to source wide string pointer updated on completion.
/// @param len Maximum bytes written to `dst`.
/// @param ps Shift state pointer, or `NULL`.
/// @return Bytes written excluding `NUL`, or `(size_t)-1` on error.
size_t wcsrtombs(char* dst, const wchar_t** src, size_t len, mbstate_t* ps)
{
    return wcsnrtombs(dst, src, static_cast<size_t>(-1), len, ps);
}

/// @brief Convert wide string `src` into multibyte buffer `dst`.
/// @param dst Destination byte buffer, or `NULL` to measure length.
/// @param src Source null-terminated wide string.
/// @param len Maximum bytes written to `dst`.
/// @return Byte count written, or `(size_t)-1` on error.
size_t wcstombs(char* dst, const wchar_t* src, size_t len)
{
    mbstate_t st { };
    const wchar_t* cursor = src;
    return wcsrtombs(dst, &cursor, len, &st);
}

/// @brief Widen single-byte character `c` in initial shift state.
/// @param c Input byte (`EOF` or `0..255`).
/// @return Wide character, or `WEOF`.
wint_t btowc(int c)
{
    if (c == EOF)
        return WEOF;
    const unsigned char uc = static_cast<unsigned char>(c);
    if (activeLocale().mode == victorios::libc::LocaleMode::Utf8 && uc >= 0x80U)
        return WEOF;
    return static_cast<wint_t>(uc);
}

/// @brief Narrow wide character `c` to a single byte when representable.
/// @param c Input wide character (`wint_t`).
/// @return Single byte (`0..255`), or `EOF`.
int wctob(wint_t c)
{
    if (c == WEOF)
        return EOF;
    if (activeLocale().mode == victorios::libc::LocaleMode::Utf8)
        return c < 0x80U ? static_cast<int>(c) : EOF;
    return c <= 0xFFU ? static_cast<int>(c) : EOF;
}

/// @brief Compute display column width of wide character `wc`.
/// @param wc Wide character.
/// @return `0`, `1`, `2`, or `-1` for non-printable controls.
int wcwidth(wchar_t wc)
{
    return victorios::libc::wcWidth(static_cast<uint32_t>(wc));
}

/// @brief Compute total display column width of up to `n` wide characters in `s`.
/// @param s Wide string pointer.
/// @param n Maximum wide characters to inspect.
/// @return Total column width, or `-1` when any character is non-printable.
int wcswidth(const wchar_t* s, size_t n)
{
    if (s == nullptr)
        return 0;
    int total = 0;
    for (size_t i = 0U; i < n && s[i] != L'\0'; ++i) {
        const int w = wcwidth(s[i]);
        if (w < 0)
            return -1;
        total += w;
    }
    return total;
}

/// @brief Compute length of null-terminated wide string `s`.
/// @param s Null-terminated wide character string.
/// @return Number of wide characters before `NUL` terminator.
size_t wcslen(const wchar_t* s)
{
    return victorios::libc::wcsLen(s);
}

/// @brief Compute bounded length of wide string `s` up to `maxlen` wide characters.
/// @param s Wide string pointer.
/// @param maxlen Maximum elements to inspect.
/// @return Wide character count before `NUL` or `maxlen`.
size_t wcsnlen(const wchar_t* s, size_t maxlen)
{
    return victorios::libc::wcsNLen(s, maxlen);
}

/// @brief Compare wide strings `lhs` and `rhs`.
/// @param lhs First wide string.
/// @param rhs Second wide string.
/// @return Negative, zero, or positive ordering difference.
int wcscmp(const wchar_t* lhs, const wchar_t* rhs)
{
    return victorios::libc::wcsCmp(lhs, rhs);
}

/// @brief Find the first occurrence of a wide substring.
/// @param haystack Wide string to search.
/// @param needle Wide substring to find.
/// @return Pointer to the first match, or `NULL`.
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
/// @param nptr Input wide string.
/// @param endptr Optional pointer receiving the first unparsed wide character.
/// @param base Numeric radix (`0` or `2..36`).
/// @return Parsed value.
extern "C" long wcstol(const wchar_t* nptr, wchar_t** endptr, int base)
{
    char buf[64] { };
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
/// @param nptr Input wide string.
/// @param endptr Optional pointer receiving the first unparsed wide character.
/// @param base Numeric radix (`0` or `2..36`).
/// @return Parsed value.
extern "C" long long wcstoll(const wchar_t* nptr, wchar_t** endptr, int base)
{
    char buf[64] { };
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
/// @param nptr Input wide string.
/// @param endptr Optional pointer receiving the first unparsed wide character.
/// @param base Numeric radix (`0` or `2..36`).
/// @return Parsed value.
extern "C" unsigned long wcstoul(const wchar_t* nptr, wchar_t** endptr, int base)
{
    char buf[64] { };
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
/// @param nptr Input wide string.
/// @param endptr Optional pointer receiving the first unparsed wide character.
/// @param base Numeric radix (`0` or `2..36`).
/// @return Parsed value.
extern "C" unsigned long long wcstoull(const wchar_t* nptr, wchar_t** endptr, int base)
{
    char buf[64] { };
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
/// @param nptr Input wide string.
/// @param endptr Optional pointer receiving the first unparsed wide character.
/// @return Parsed value.
extern "C" double wcstod(const wchar_t* nptr, wchar_t** endptr)
{
    char buf[64] { };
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
/// @param nptr Input wide string.
/// @param endptr Optional pointer receiving the first unparsed wide character.
/// @return Parsed value.
extern "C" float wcstof(const wchar_t* nptr, wchar_t** endptr)
{
    return static_cast<float>(wcstod(nptr, endptr));
}

/// @brief Convert a wide string to `long double`.
/// @param nptr Input wide string.
/// @param endptr Optional pointer receiving the first unparsed wide character.
/// @return Parsed value.
extern "C" long double wcstold(const wchar_t* nptr, wchar_t** endptr)
{
    return static_cast<long double>(wcstod(nptr, endptr));
}

/// @brief Compare at most `n` wide characters from `lhs` and `rhs`.
/// @param lhs First wide string.
/// @param rhs Second wide string.
/// @param n Maximum wide characters to compare.
/// @return Negative, zero, or positive ordering difference.
int wcsncmp(const wchar_t* lhs, const wchar_t* rhs, size_t n)
{
    return victorios::libc::wcsNCmp(lhs, rhs, n);
}

/// @brief Copy null-terminated wide string `src` into `dst`.
/// @param dst Destination wide buffer.
/// @param src Source null-terminated wide string.
/// @return `dst`.
wchar_t* wcscpy(wchar_t* dst, const wchar_t* src)
{
    return victorios::libc::wcsCpy(dst, src);
}

/// @brief Copy up to `n` wide characters from `src` into `dst`.
/// @param dst Destination wide buffer.
/// @param src Source wide string.
/// @param n Maximum wide characters written to `dst`.
/// @return `dst`.
wchar_t* wcsncpy(wchar_t* dst, const wchar_t* src, size_t n)
{
    return victorios::libc::wcsNCpy(dst, src, n);
}

/// @brief Copy wide string `src` into `dst` and return pointer to terminating `NUL`.
/// @param dst Destination wide buffer.
/// @param src Source wide string.
/// @return Pointer to trailing `NUL` in `dst`.
wchar_t* wcpcpy(wchar_t* dst, const wchar_t* src)
{
    const size_t len = victorios::libc::wcsLen(src);
    (void)victorios::libc::wcsCpy(dst, src);
    return dst + len;
}

/// @brief Copy up to `n` wide characters from `src` and return pointer to `NUL` or `dst + n`.
/// @param dst Destination wide buffer.
/// @param src Source wide string.
/// @param n Maximum wide characters written.
/// @return Pointer to trailing `NUL` or `dst + n`.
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
/// @param s Source wide string.
/// @return Heap-allocated wide copy, or `NULL`.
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
/// @param dst Destination wide buffer.
/// @param src Source wide string.
/// @param size Destination capacity in wide characters.
/// @return Total wide length of `src`.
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
/// @param dst Destination wide buffer.
/// @param src Source wide string.
/// @param size Destination capacity in wide characters.
/// @return Combined intended wide string length.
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
/// @param s Wide string pointer.
/// @param wc Target wide character.
/// @return Matching pointer, or `NULL`.
wchar_t* wcschr(const wchar_t* s, wchar_t wc)
{
    return __builtin_bit_cast(wchar_t*, victorios::libc::wcsChr(s, wc));
}

/// @brief Locate last occurrence of wide character `wc` in `s`.
/// @param s Wide string pointer.
/// @param wc Target wide character.
/// @return Matching pointer, or `NULL`.
wchar_t* wcsrchr(const wchar_t* s, wchar_t wc)
{
    return __builtin_bit_cast(wchar_t*, victorios::libc::wcsRChr(s, wc));
}

/// @brief Compare `n` wide characters in buffers `lhs` and `rhs`.
/// @param lhs First wide buffer.
/// @param rhs Second wide buffer.
/// @param n Wide element count.
/// @return Negative, zero, or positive ordering difference.
int wmemcmp(const wchar_t* lhs, const wchar_t* rhs, size_t n)
{
    return victorios::libc::wMemCmp(lhs, rhs, n);
}

/// @brief Copy `n` non-overlapping wide characters from `src` to `dst`.
/// @param dst Destination wide buffer.
/// @param src Source wide buffer.
/// @param n Wide element count.
/// @return `dst`.
wchar_t* wmemcpy(wchar_t* dst, const wchar_t* src, size_t n)
{
    return victorios::libc::wMemCpy(dst, src, n);
}

/// @brief Copy `n` potentially overlapping wide characters from `src` to `dst`.
/// @param dst Destination wide buffer.
/// @param src Source wide buffer.
/// @param n Wide element count.
/// @return `dst`.
wchar_t* wmemmove(wchar_t* dst, const wchar_t* src, size_t n)
{
    return victorios::libc::wMemMove(dst, src, n);
}

/// @brief Fill `n` wide characters at `dst` with `wc`.
/// @param dst Destination wide buffer.
/// @param wc Fill wide character.
/// @param n Wide element count.
/// @return `dst`.
wchar_t* wmemset(wchar_t* dst, wchar_t wc, size_t n)
{
    return victorios::libc::wMemSet(dst, wc, n);
}

/// @brief Search `n` wide characters at `s` for `wc`.
/// @param s Wide buffer pointer.
/// @param wc Target wide character.
/// @param n Wide element count.
/// @return Matching pointer, or `NULL`.
wchar_t* wmemchr(const wchar_t* s, wchar_t wc, size_t n)
{
    return __builtin_bit_cast(wchar_t*, victorios::libc::wMemChr(s, wc, n));
}

/// @brief Format wide string output into `wcs` using variadic argument list `ap`.
/// @param wcs Destination wide buffer.
/// @param maxlen Maximum wide characters including `NUL`.
/// @param format Wide format string.
/// @param ap Variadic argument list.
/// @return Wide character count written, or `-1` on truncation or error.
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
/// @param wcs Destination wide buffer.
/// @param maxlen Maximum wide characters including `NUL`.
/// @param format Wide format string.
/// @return Wide character count written, or `-1` on truncation or error.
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
/// @param wcs Destination wide buffer.
/// @param maxsize Maximum wide characters including `NUL`.
/// @param format Wide format string.
/// @param timeptr Input broken-down time pointer.
/// @return Wide characters written excluding `NUL`, or `0` on overflow.
size_t wcsftime(wchar_t* wcs, size_t maxsize, const wchar_t* format, const struct tm* timeptr)
{
    if (wcs == nullptr || format == nullptr || timeptr == nullptr || maxsize == 0U)
        return 0U;
    char narrowFmt[128] { };
    const wchar_t* fmtCursor = format;
    if (wcsrtombs(narrowFmt, &fmtCursor, sizeof(narrowFmt) - 1U, nullptr) == static_cast<size_t>(-1))
        return 0U;
    char narrowOut[256] { };
    if (strftime(narrowOut, sizeof(narrowOut), narrowFmt, timeptr) == 0U)
        return 0U;
    const char* outCursor = narrowOut;
    const size_t wLen     = mbsrtowcs(wcs, &outCursor, maxsize, nullptr);
    return wLen == static_cast<size_t>(-1) ? 0U : wLen;
}

/// @brief Test whether `wc` is an alphanumeric wide character.
/// @param wc Wide character (`wint_t`).
/// @return Non-zero when alphanumeric, or `0`.
int iswalnum(wint_t wc)
{
    return (wc != WEOF && victorios::libc::isWAlnum(wc)) ? 1 : 0;
}

/// @brief Test whether `wc` is an alphabetic wide character.
/// @param wc Wide character (`wint_t`).
/// @return Non-zero when alphabetic, or `0`.
int iswalpha(wint_t wc)
{
    return (wc != WEOF && victorios::libc::isWAlpha(wc)) ? 1 : 0;
}

/// @brief Test whether `wc` is a horizontal blank wide character.
/// @param wc Wide character (`wint_t`).
/// @return Non-zero when blank, or `0`.
int iswblank(wint_t wc)
{
    return (wc != WEOF && victorios::libc::isWBlank(wc)) ? 1 : 0;
}

/// @brief Test whether `wc` is a control wide character.
/// @param wc Wide character (`wint_t`).
/// @return Non-zero when control, or `0`.
int iswcntrl(wint_t wc)
{
    return (wc != WEOF && victorios::libc::isWCntrl(wc)) ? 1 : 0;
}

/// @brief Test whether `wc` is a decimal digit wide character.
/// @param wc Wide character (`wint_t`).
/// @return Non-zero when decimal digit, or `0`.
int iswdigit(wint_t wc)
{
    return (wc != WEOF && victorios::libc::isWDigit(wc)) ? 1 : 0;
}

/// @brief Test whether `wc` is a visible graphic wide character.
/// @param wc Wide character (`wint_t`).
/// @return Non-zero when graphic, or `0`.
int iswgraph(wint_t wc)
{
    return (wc != WEOF && victorios::libc::isWGraph(wc)) ? 1 : 0;
}

/// @brief Test whether `wc` is a lowercase wide character.
/// @param wc Wide character (`wint_t`).
/// @return Non-zero when lowercase, or `0`.
int iswlower(wint_t wc)
{
    return (wc != WEOF && victorios::libc::isWLower(wc)) ? 1 : 0;
}

/// @brief Test whether `wc` is a printable wide character.
/// @param wc Wide character (`wint_t`).
/// @return Non-zero when printable, or `0`.
int iswprint(wint_t wc)
{
    return (wc != WEOF && victorios::libc::isWPrint(wc)) ? 1 : 0;
}

/// @brief Test whether `wc` is a punctuation wide character.
/// @param wc Wide character (`wint_t`).
/// @return Non-zero when punctuation, or `0`.
int iswpunct(wint_t wc)
{
    return (wc != WEOF && victorios::libc::isWPunct(wc)) ? 1 : 0;
}

/// @brief Test whether `wc` is a whitespace wide character.
/// @param wc Wide character (`wint_t`).
/// @return Non-zero when whitespace, or `0`.
int iswspace(wint_t wc)
{
    return (wc != WEOF && victorios::libc::isWSpace(wc)) ? 1 : 0;
}

/// @brief Test whether `wc` is an uppercase wide character.
/// @param wc Wide character (`wint_t`).
/// @return Non-zero when uppercase, or `0`.
int iswupper(wint_t wc)
{
    return (wc != WEOF && victorios::libc::isWUpper(wc)) ? 1 : 0;
}

/// @brief Test whether `wc` is a hexadecimal digit wide character.
/// @param wc Wide character (`wint_t`).
/// @return Non-zero when hexadecimal digit, or `0`.
int iswxdigit(wint_t wc)
{
    return (wc != WEOF && victorios::libc::isWXDigit(wc)) ? 1 : 0;
}

/// @brief Convert uppercase wide character `wc` to lowercase.
/// @param wc Wide character (`wint_t`).
/// @return Lowercase wide character, or `wc` unchanged.
wint_t towlower(wint_t wc)
{
    return wc == WEOF ? WEOF : victorios::libc::toWLower(wc);
}

/// @brief Convert lowercase wide character `wc` to uppercase.
/// @param wc Wide character (`wint_t`).
/// @return Uppercase wide character, or `wc` unchanged.
wint_t towupper(wint_t wc)
{
    return wc == WEOF ? WEOF : victorios::libc::toWUpper(wc);
}

/// @brief Table entry pairing a wide character class name, descriptor, and predicate.
struct WClassEntry {
    /// @brief POSIX class name string.
    const char* name;
    /// @brief Property descriptor constant.
    wctype_t desc;
    /// @brief Classification predicate function.
    int (*pred)(wint_t);
};

/// @brief Lookup table backing `wctype` and `iswctype`.
static constexpr WClassEntry kWClassTable[] = {
    { "alnum", kWClassAlnum, iswalnum },
    { "alpha", kWClassAlpha, iswalpha },
    { "blank", kWClassBlank, iswblank },
    { "cntrl", kWClassCntrl, iswcntrl },
    { "digit", kWClassDigit, iswdigit },
    { "graph", kWClassGraph, iswgraph },
    { "lower", kWClassLower, iswlower },
    { "print", kWClassPrint, iswprint },
    { "punct", kWClassPunct, iswpunct },
    { "space", kWClassSpace, iswspace },
    { "upper", kWClassUpper, iswupper },
    { "xdigit", kWClassXDigit, iswxdigit },
};

/// @brief Look up wide character property class named `name`.
/// @param name Class name (`"alpha"`, `"digit"`, or `"space"`).
/// @return Property descriptor, or `0` when unknown.
wctype_t wctype(const char* name)
{
    if (name == nullptr)
        return 0U;
    for (const WClassEntry& entry : kWClassTable) {
        if (strcmp(name, entry.name) == 0)
            return entry.desc;
    }
    return 0U;
}

/// @brief Test whether `wc` belongs to wide character class `desc`.
/// @param wc Wide character (`wint_t`).
/// @param desc Property descriptor returned by `wctype`.
/// @return Non-zero when `wc` matches `desc`, or `0`.
int iswctype(wint_t wc, wctype_t desc)
{
    for (const WClassEntry& entry : kWClassTable) {
        if (entry.desc == desc)
            return entry.pred(wc);
    }
    return 0;
}

/// @brief Look up wide character case mapping named `name`.
/// @param name Mapping name (`"tolower"` or `"toupper"`).
/// @return Mapping descriptor, or `0` when unknown.
wctrans_t wctrans(const char* name)
{
    if (name == nullptr)
        return 0U;
    if (strcmp(name, "tolower") == 0)
        return kWTransLower;
    if (strcmp(name, "toupper") == 0)
        return kWTransUpper;
    return 0U;
}

/// @brief Apply wide character case mapping `desc` to `wc`.
/// @param wc Wide character (`wint_t`).
/// @param desc Mapping descriptor returned by `wctrans`.
/// @return Transformed wide character.
wint_t towctrans(wint_t wc, wctrans_t desc)
{
    if (desc == kWTransLower)
        return towlower(wc);
    if (desc == kWTransUpper)
        return towupper(wc);
    return wc;
}

/// @brief Narrow string scanf entry point (defined in Stdio.cpp).
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
extern "C" int vsscanf(const char* str, const char* format, va_list ap);

/// @brief Wide string scanf: convert input and format to narrow, then parse.
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
int vswscanf(const wchar_t* s, const wchar_t* format, va_list ap);

/// @brief Lazy wide-to-narrow byte feeder used by `vfwscanf`.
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
    char byteBuf[8] { };
    /// @brief Valid byte count in `byteBuf`.
    size_t byteLen { 0U };
    /// @brief Current read position inside `byteBuf`.
    size_t bytePos { 0U };

    /// @brief Read the next narrow byte from `stream`, converting wide characters lazily.
    /// @return Unsigned byte value, or `-1` on `WEOF`.
    int nextByte() noexcept
    {
        while (bytePos >= byteLen) {
            if (hasPending) {
                const wchar_t wc = pendingWc;
                hasPending       = false;
                mbstate_t st { };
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

    /// @brief Fetch one byte, returning `pushedByte` first when set.
    /// @return Unsigned byte value, or `-1`.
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

    WideScanFeeder feeder { };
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
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
int vwscanf(const wchar_t* format, va_list ap)
{
    return vfwscanf(stdin, format, ap);
}

/// @brief Wide stdin scanf.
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
/// @param b Leading byte (`>= 0x80`).
/// @return Sequence length (`2..4`), or `0` on invalid lead byte.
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
/// @param s Stream holding `mbNeed` bytes in `mbBuf`.
/// @return Decoded wide character, or `WEOF` with `errno = EILSEQ`.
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
/// @param stream Source stream.
/// @param s Underlying `FileStream`.
/// @return True when all continuation bytes were collected cleanly.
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
/// @param stream Source stream.
/// @return Wide character value, or `WEOF` on end-of-file or error.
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
wint_t getwc(FILE* stream)
{
    return fgetwc(stream);
}

/// @brief Read a wide character from stdin.
wint_t getwchar(void)
{
    return fgetwc(stdin);
}

/// @brief Push a wide character back onto a stream.
wint_t ungetwc(wint_t wc, FILE* stream)
{
    if (stream == nullptr || wc == WEOF)
        return WEOF;
    return ungetc(static_cast<int>(wc), stream) == EOF ? WEOF : wc;
}

/// @brief Translate `msgid` in the current message domain (`C`/`POSIX` passthrough).
/// @param msgid Source message string.
/// @return `msgid` cast to mutable pointer.
char* gettext(const char* msgid)
{
    return victorios::libc::unconstChar(msgid);
}

/// @brief Translate `msgid` in `domainname` (`C`/`POSIX` passthrough).
/// @param domainname Domain name, or `NULL`.
/// @param msgid Source message string.
/// @return `msgid` cast to mutable pointer.
char* dgettext(const char* domainname, const char* msgid)
{
    (void)domainname;
    return victorios::libc::unconstChar(msgid);
}

/// @brief Translate `msgid` in `domainname` and `category` (`C`/`POSIX` passthrough).
/// @param domainname Domain name, or `NULL`.
/// @param msgid Source message string.
/// @param category Locale category.
/// @return `msgid` cast to mutable pointer.
char* dcgettext(const char* domainname, const char* msgid, int category)
{
    (void)domainname;
    (void)category;
    return victorios::libc::unconstChar(msgid);
}

/// @brief Select singular or plural form for `n` (`C`/`POSIX` passthrough).
/// @param msgid Singular form string.
/// @param msgid_plural Plural form string.
/// @param n Item count.
/// @return `msgid` when `n == 1`, otherwise `msgid_plural`.
char* ngettext(const char* msgid, const char* msgid_plural, unsigned long n)
{
    return victorios::libc::unconstChar(victorios::libc::selectPluralMessage(msgid, msgid_plural, n));
}

/// @brief Select singular or plural form in `domainname` (`C`/`POSIX` passthrough).
/// @param domainname Domain name, or `NULL`.
/// @param msgid Singular form string.
/// @param msgid_plural Plural form string.
/// @param n Item count.
/// @return `msgid` when `n == 1`, otherwise `msgid_plural`.
char* dngettext(const char* domainname, const char* msgid, const char* msgid_plural, unsigned long n)
{
    (void)domainname;
    return victorios::libc::unconstChar(victorios::libc::selectPluralMessage(msgid, msgid_plural, n));
}

/// @brief Select singular or plural form in `domainname` and `category`.
/// @param domainname Domain name, or `NULL`.
/// @param msgid Singular form string.
/// @param msgid_plural Plural form string.
/// @param n Item count.
/// @param category Locale category.
/// @return `msgid` when `n == 1`, otherwise `msgid_plural`.
char* dcngettext(const char* domainname, const char* msgid, const char* msgid_plural, unsigned long n, int category)
{
    (void)domainname;
    (void)category;
    return victorios::libc::unconstChar(victorios::libc::selectPluralMessage(msgid, msgid_plural, n));
}

/// @brief Translate `msgid` using `locale` (`C`/`POSIX` passthrough).
/// @param msgid Source message string.
/// @param locale Locale handle.
/// @return Translated string pointer.
char* gettext_l(const char* msgid, locale_t locale)
{
    (void)locale;
    return victorios::libc::unconstChar(msgid);
}

/// @brief Translate `msgid` in `domainname` using `locale`.
/// @param domainname Domain name, or `NULL`.
/// @param msgid Source message string.
/// @param locale Locale handle.
/// @return Translated string pointer.
char* dgettext_l(const char* domainname, const char* msgid, locale_t locale)
{
    (void)domainname;
    (void)locale;
    return victorios::libc::unconstChar(msgid);
}

/// @brief Translate `msgid` in `domainname` and `category` using `locale`.
/// @param domainname Domain name, or `NULL`.
/// @param msgid Source message string.
/// @param category Locale category.
/// @param locale Locale handle.
/// @return Translated string pointer.
char* dcgettext_l(const char* domainname, const char* msgid, int category, locale_t locale)
{
    (void)domainname;
    (void)category;
    (void)locale;
    return victorios::libc::unconstChar(msgid);
}

/// @brief Select singular or plural form using `locale`.
/// @param msgid Singular form string.
/// @param msgid_plural Plural form string.
/// @param n Item count.
/// @param locale Locale handle.
/// @return `msgid` when `n == 1`, otherwise `msgid_plural`.
char* ngettext_l(const char* msgid, const char* msgid_plural, unsigned long n, locale_t locale)
{
    (void)locale;
    return victorios::libc::unconstChar(victorios::libc::selectPluralMessage(msgid, msgid_plural, n));
}

/// @brief Select singular or plural form in `domainname` using `locale`.
/// @param domainname Domain name, or `NULL`.
/// @param msgid Singular form string.
/// @param msgid_plural Plural form string.
/// @param n Item count.
/// @param locale Locale handle.
/// @return `msgid` when `n == 1`, otherwise `msgid_plural`.
char* dngettext_l(const char* domainname, const char* msgid, const char* msgid_plural, unsigned long n, locale_t locale)
{
    (void)domainname;
    (void)locale;
    return victorios::libc::unconstChar(victorios::libc::selectPluralMessage(msgid, msgid_plural, n));
}
// clean-allow: CC-002
/// @brief Select singular or plural form in `domainname` and `category` using `locale`.
/// @param domainname Domain name, or `NULL`.
/// @param msgid Singular form string.
/// @param msgid_plural Plural form string.
/// @param n Item count.
/// @param category Locale category.
/// @param locale Locale handle.
/// @return `msgid` when `n == 1`, otherwise `msgid_plural`.
char* dcngettext_l(
    const char* domainname, const char* msgid, const char* msgid_plural, unsigned long n, int category, locale_t locale)
{
    (void)domainname;
    (void)category;
    (void)locale;
    return victorios::libc::unconstChar(victorios::libc::selectPluralMessage(msgid, msgid_plural, n));
}

/// @brief Get or set the current message domain name.
/// @param domainname New domain name, or `NULL` to query.
/// @return Active domain name string.
char* textdomain(const char* domainname)
{
    return victorios::libc::unconstChar(domainname != nullptr ? domainname : "messages");
}

/// @brief Associate `domainname` with directory `dirname`.
/// @param domainname Domain name.
/// @param dirname Directory path, or `NULL` to query.
/// @return Directory path string.
char* bindtextdomain(const char* domainname, const char* dirname)
{
    (void)domainname;
    return victorios::libc::unconstChar(dirname != nullptr ? dirname : "/usr/share/locale");
}

/// @brief Associate `domainname` with output character set `codeset`.
/// @param domainname Domain name.
/// @param codeset Character set name, or `NULL` to query.
/// @return Character set name string.
char* bind_textdomain_codeset(const char* domainname, const char* codeset)
{
    (void)domainname;
    return victorios::libc::unconstChar(codeset != nullptr ? codeset : "UTF-8");
}

/// @brief Test whether `wc` is alphanumeric in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Non-zero when alphanumeric, or `0`.
int iswalnum_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return iswalnum(wc);
}

/// @brief Test whether `wc` is alphabetic in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Non-zero when alphabetic, or `0`.
int iswalpha_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return iswalpha(wc);
}

/// @brief Test whether `wc` is blank in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Non-zero when blank, or `0`.
int iswblank_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return iswblank(wc);
}

/// @brief Test whether `wc` is a control character in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Non-zero when control, or `0`.
int iswcntrl_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return iswcntrl(wc);
}

/// @brief Test whether `wc` belongs to wide class `desc` in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param desc Property descriptor returned by `wctype_l`.
/// @param locale Locale handle.
/// @return Non-zero when `wc` matches `desc`, or `0`.
int iswctype_l(wint_t wc, wctype_t desc, locale_t locale)
{
    (void)locale;
    return iswctype(wc, desc);
}

/// @brief Test whether `wc` is a decimal digit in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Non-zero when decimal digit, or `0`.
int iswdigit_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return iswdigit(wc);
}

/// @brief Test whether `wc` is a graphic character in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Non-zero when graphic, or `0`.
int iswgraph_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return iswgraph(wc);
}

/// @brief Test whether `wc` is lowercase in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Non-zero when lowercase, or `0`.
int iswlower_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return iswlower(wc);
}

/// @brief Test whether `wc` is printable in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Non-zero when printable, or `0`.
int iswprint_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return iswprint(wc);
}

/// @brief Test whether `wc` is punctuation in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Non-zero when punctuation, or `0`.
int iswpunct_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return iswpunct(wc);
}

/// @brief Test whether `wc` is whitespace in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Non-zero when whitespace, or `0`.
int iswspace_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return iswspace(wc);
}

/// @brief Test whether `wc` is uppercase in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Non-zero when uppercase, or `0`.
int iswupper_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return iswupper(wc);
}

/// @brief Test whether `wc` is a hexadecimal digit in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Non-zero when hexadecimal digit, or `0`.
int iswxdigit_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return iswxdigit(wc);
}

/// @brief Apply wide case mapping `desc` to `wc` in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param desc Mapping descriptor returned by `wctrans_l`.
/// @param locale Locale handle.
/// @return Transformed wide character.
wint_t towctrans_l(wint_t wc, wctrans_t desc, locale_t locale)
{
    (void)locale;
    return towctrans(wc, desc);
}

/// @brief Convert uppercase `wc` to lowercase in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Lowercase wide character, or `wc` unchanged.
wint_t towlower_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return towlower(wc);
}

/// @brief Convert lowercase `wc` to uppercase in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Uppercase wide character, or `wc` unchanged.
wint_t towupper_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return towupper(wc);
}

/// @brief Look up wide case mapping named `name` in `locale`.
/// @param name Mapping name (`"tolower"` or `"toupper"`).
/// @param locale Locale handle.
/// @return Mapping descriptor, or `0` when unknown.
wctrans_t wctrans_l(const char* name, locale_t locale)
{
    (void)locale;
    return wctrans(name);
}

/// @brief Look up wide property class named `name` in `locale`.
/// @param name Class name string.
/// @param locale Locale handle.
/// @return Property descriptor, or `0` when unknown.
wctype_t wctype_l(const char* name, locale_t locale)
{
    (void)locale;
    return wctype(name);
}

/// @brief Open a dynamically growing wide-character memory stream.
/// @param bufp Output buffer pointer updated on flush or close.
/// @param sizep Output wide-character count pointer.
/// @return Stream pointer, or `NULL` with `errno` set.
FILE* open_wmemstream(wchar_t** bufp, size_t* sizep)
{
    if (bufp == nullptr || sizep == nullptr) {
        errno = EINVAL;
        return nullptr;
    }
    errno = ENOTSUP;
    return nullptr;
}

/// @brief Compare two wide strings ignoring ASCII case.
/// @param a First wide string.
/// @param b Second wide string.
/// @return Negative, zero, or positive ordering value.
int wcscasecmp(const wchar_t* a, const wchar_t* b)
{
    while (*a != L'\0' && *b != L'\0') {
        const wint_t ca = towlower(static_cast<wint_t>(*a));
        const wint_t cb = towlower(static_cast<wint_t>(*b));
        if (ca != cb)
            return ca < cb ? -1 : 1;
        ++a;
        ++b;
    }
    const wint_t ca = towlower(static_cast<wint_t>(*a));
    const wint_t cb = towlower(static_cast<wint_t>(*b));
    return ca == cb ? 0 : (ca < cb ? -1 : 1);
}

/// @brief Compare two wide strings ignoring case in `locale`.
/// @param a First wide string.
/// @param b Second wide string.
/// @param locale Locale handle.
/// @return Negative, zero, or positive ordering value.
int wcscasecmp_l(const wchar_t* a, const wchar_t* b, locale_t locale)
{
    (void)locale;
    return wcscasecmp(a, b);
}

/// @brief Compare two wide strings using collation order in `locale`.
/// @param a First wide string.
/// @param b Second wide string.
/// @param locale Locale handle.
/// @return Negative, zero, or positive ordering value.
int wcscoll_l(const wchar_t* a, const wchar_t* b, locale_t locale)
{
    (void)locale;
    return wcscmp(a, b);
}

/// @brief Compare up to `n` wide characters ignoring ASCII case.
/// @param a First wide string.
/// @param b Second wide string.
/// @param n Maximum wide characters to compare.
/// @return Negative, zero, or positive ordering value.
int wcsncasecmp(const wchar_t* a, const wchar_t* b, size_t n)
{
    for (size_t i = 0U; i < n; ++i) {
        const wint_t ca = towlower(static_cast<wint_t>(a[i]));
        const wint_t cb = towlower(static_cast<wint_t>(b[i]));
        if (ca != cb)
            return ca < cb ? -1 : 1;
        if (ca == L'\0')
            return 0;
    }
    return 0;
}

/// @brief Compare up to `n` wide characters ignoring case in `locale`.
/// @param a First wide string.
/// @param b Second wide string.
/// @param n Maximum wide characters to compare.
/// @param locale Locale handle.
/// @return Negative, zero, or positive ordering value.
int wcsncasecmp_l(const wchar_t* a, const wchar_t* b, size_t n, locale_t locale)
{
    (void)locale;
    return wcsncasecmp(a, b, n);
}

/// @brief Transform `src` for collation in `locale` into `dst`.
/// @param dst Destination wide buffer.
/// @param src Source wide string.
/// @param n Maximum wide characters to store.
/// @param locale Locale handle.
/// @return Length of the transformed wide string.
size_t wcsxfrm_l(wchar_t* dst, const wchar_t* src, size_t n, locale_t locale)
{
    (void)locale;
    const size_t len = wcslen(src);
    if (dst != nullptr && n > 0U) {
        const size_t copy = len < (n - 1U) ? len : (n - 1U);
        for (size_t i = 0U; i < copy; ++i)
            dst[i] = src[i];
        dst[copy] = L'\0';
    }
    return len;
}

} // extern "C"
