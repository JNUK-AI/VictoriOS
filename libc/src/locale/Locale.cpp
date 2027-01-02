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
/// @satisfies POSIX-2024-STR-001-12
struct LocaleObject {
    /// @brief Active encoding mode.
    victorios::libc::LocaleMode mode { victorios::libc::LocaleMode::PosixC };
    /// @brief Canonical locale name buffer.
    char name[32] { "C" };
};

/// @brief Return the effective locale object for the calling thread. @return Result.
const LocaleObject& activeLocale() noexcept;

/// @brief Return the active encoding mode for an explicit or thread locale. @param locale Input. @return Result.
victorios::libc::LocaleMode modeForLocale(locale_t locale) noexcept;

/// @brief Check whether a named locale object selects UTF-8 encoding. @param loc Input. @return Result.
bool isUtf8LocaleObject(const LocaleObject& loc) noexcept;

} // namespace victorios::libc::locale_internal
#pragma GCC visibility pop

namespace {

/// @brief Global process locale object initialised to `"C"`.
victorios::libc::locale_internal::LocaleObject g_globalLocale {};

/// @brief Return calling thread `ThreadControlBlock` pointer via `%fs:0`. @return Result.
/// @satisfies POSIX-2024-STR-001-12
victorios::libc::ThreadControlBlock* currentLocaleTcb() noexcept
{
    victorios::libc::ThreadControlBlock* tcb = nullptr;
    asm volatile("mov %%fs:0, %0" : "=r"(tcb));
    return tcb;
}

/// @brief Return calling thread `victorios::libc::locale_internal::LocaleObject` pointer, or `nullptr` for global
/// @return Result. locale.
/// @satisfies POSIX-2024-STR-001-12
victorios::libc::locale_internal::LocaleObject* getThreadLocale() noexcept
{
    auto* tcb = currentLocaleTcb();
    return tcb != nullptr ? static_cast<victorios::libc::locale_internal::LocaleObject*>(tcb->threadLocale) : nullptr;
}

/// @brief Store calling thread `victorios::libc::locale_internal::LocaleObject` pointer into `TCB`. @param loc Input.
/// @satisfies POSIX-2024-STR-001-12
void setThreadLocale(victorios::libc::locale_internal::LocaleObject* loc) noexcept
{
    auto* tcb = currentLocaleTcb();
    if (tcb != nullptr)
        tcb->threadLocale = loc;
}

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

/// @brief Internal fallback `mbstate_t` used when callers pass `NULL`.
mbstate_t g_defaultMbState {};

/// @brief Copy `victorios::libc::Utf8State` out of `mbstate_t`. @param ps Input. @return Result.
/// @satisfies POSIX-2024-STR-001-12
victorios::libc::Utf8State readState(const mbstate_t* ps) noexcept
{
    if (ps == nullptr)
        return victorios::libc::Utf8State {};
    return victorios::libc::Utf8State { ps->__codepoint, ps->__remaining, ps->__expected };
}

/// @brief Write `Utf8State` back into `mbstate_t`. @param ps Input. @param st Input.
/// @satisfies POSIX-2024-STR-001-12
void writeState(mbstate_t* ps, const victorios::libc::Utf8State& st) noexcept
{
    if (ps == nullptr)
        return;
    ps->__codepoint = st.codepoint;
    ps->__remaining = st.remaining;
    ps->__expected  = st.expected;
}

/// @brief Copy locale string `src` into fixed buffer `dst`. @param dst Input. @param cap Input. @param src Input.
/// @satisfies POSIX-2024-STR-001-12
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

#pragma GCC visibility push(hidden)
/// @brief Internal locale state helpers shared across locale translation units.
namespace victorios::libc::locale_internal {

/// @brief Return the effective locale object for the calling thread.
/// @satisfies POSIX-2024-STR-001-12
const LocaleObject& activeLocale() noexcept
{
    auto* thr = getThreadLocale();
    return thr != nullptr ? *thr : g_globalLocale;
}

/// @brief Return the active encoding mode for an explicit or thread locale.
/// @satisfies POSIX-2024-STR-001-12
victorios::libc::LocaleMode modeForLocale(locale_t locale) noexcept
{
    if (locale == nullptr)
        return activeLocale().mode;
    return static_cast<const LocaleObject*>(locale)->mode;
}

/// @brief Check whether a named locale object selects UTF-8 encoding.
/// @satisfies POSIX-2024-STR-001-12
bool isUtf8LocaleObject(const LocaleObject& loc) noexcept
{
    return loc.mode == victorios::libc::LocaleMode::Utf8;
}

} // namespace victorios::libc::locale_internal
#pragma GCC visibility pop

extern "C" {

/// @brief Return maximum multibyte character byte length for the active locale.
/// @satisfies POSIX-2024-STR-001-49
size_t __victorios_mb_cur_max(void)
{
    return victorios::libc::locale_internal::activeLocale().mode == victorios::libc::LocaleMode::Utf8 ? 4U : 1U;
}

/// @brief Query or set the process locale for `category`.
/// @satisfies POSIX-2024-STR-001-49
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
/// @satisfies POSIX-2024-STR-001-49
struct lconv* localeconv(void)
{
    return &g_cLconv;
}

/// @brief Create or update a locale object for categories selected by `category_mask`.
/// @satisfies POSIX-2024-STR-001-49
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

    auto* obj = static_cast<victorios::libc::locale_internal::LocaleObject*>(base);
    if (obj == nullptr) {
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        obj = static_cast<victorios::libc::locale_internal::LocaleObject*>(
            calloc(1U, sizeof(victorios::libc::locale_internal::LocaleObject)));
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
/// @satisfies POSIX-2024-STR-001-49
locale_t duplocale(locale_t locobj)
{
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    auto* copy = static_cast<victorios::libc::locale_internal::LocaleObject*>(
        calloc(1U, sizeof(victorios::libc::locale_internal::LocaleObject)));
    if (copy == nullptr) {
        errno = ENOMEM;
        return nullptr;
    }
    if (locobj == LC_GLOBAL_LOCALE || locobj == nullptr) {
        *copy = g_globalLocale;
    } else {
        *copy = *static_cast<const victorios::libc::locale_internal::LocaleObject*>(locobj);
    }
    return static_cast<locale_t>(copy);
}

/// @brief Release locale object `locobj` allocated by `newlocale` or `duplocale`.
/// @satisfies POSIX-2024-STR-001-49
void freelocale(locale_t locobj)
{
    if (locobj != nullptr && locobj != LC_GLOBAL_LOCALE)
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        free(locobj);
}

/// @brief Set or query the calling thread active locale object.
/// @satisfies POSIX-2024-STR-001-49
locale_t uselocale(locale_t newloc)
{
    auto* cur     = getThreadLocale();
    locale_t prev = cur != nullptr ? static_cast<locale_t>(cur) : LC_GLOBAL_LOCALE;
    if (newloc != nullptr) {
        setThreadLocale(newloc == LC_GLOBAL_LOCALE
                ? nullptr
                : static_cast<victorios::libc::locale_internal::LocaleObject*>(newloc));
    }
    return prev;
}

/// @brief Key-value table entry for `nl_langinfo_l` string items.
/// @satisfies POSIX-2024-STR-001-49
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
/// @satisfies POSIX-2024-STR-001-49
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
/// @satisfies POSIX-2024-STR-001-49
char* nl_langinfo_l(nl_item item, locale_t locale)
{
    const victorios::libc::locale_internal::LocaleObject* loc = (locale == nullptr || locale == LC_GLOBAL_LOCALE)
        ? &g_globalLocale
        : static_cast<const victorios::libc::locale_internal::LocaleObject*>(locale);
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
/// @satisfies POSIX-2024-STR-001-50
char* nl_langinfo(nl_item item)
{
    auto* thr          = getThreadLocale();
    const locale_t cur = thr != nullptr ? static_cast<locale_t>(thr) : LC_GLOBAL_LOCALE;
    return nl_langinfo_l(item, cur);
}

/// @brief Test whether conversion state `ps` is in initial shift state.
/// @satisfies POSIX-2024-STR-001-50
int mbsinit(const mbstate_t* ps)
{
    return (ps == nullptr || ps->__remaining == 0U) ? 1 : 0;
}

/// @brief Decode one multibyte character from `s` into `pwc`.
/// @satisfies POSIX-2024-STR-001-50
size_t mbrtowc(wchar_t* pwc, const char* s, size_t n, mbstate_t* ps)
{
    mbstate_t* statePtr = ps != nullptr ? ps : &g_defaultMbState;
    auto st             = readState(statePtr);
    uint32_t cp         = 0U;
    const bool utf8Mode = victorios::libc::locale_internal::activeLocale().mode == victorios::libc::LocaleMode::Utf8;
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
/// @satisfies POSIX-2024-STR-001-50
size_t wcrtomb(char* s, wchar_t wc, mbstate_t* ps)
{
    mbstate_t* statePtr = ps != nullptr ? ps : &g_defaultMbState;
    *statePtr           = mbstate_t {};
    if (s == nullptr)
        return 1U;
    const bool utf8Mode = victorios::libc::locale_internal::activeLocale().mode == victorios::libc::LocaleMode::Utf8;
    const size_t rc     = victorios::libc::utf8Encode(s, static_cast<uint32_t>(wc), utf8Mode);
    if (rc == static_cast<size_t>(-1))
        errno = EILSEQ;
    return rc;
}

/// @brief Inspect length in bytes of the next multibyte character in `s`.
/// @satisfies POSIX-2024-STR-001-50
size_t mbrlen(const char* s, size_t n, mbstate_t* ps)
{
    static mbstate_t s_mbrlenState {};
    return mbrtowc(nullptr, s, n, ps != nullptr ? ps : &s_mbrlenState);
}

/// @brief Inspect byte length of the multibyte character at `s`.
/// @satisfies POSIX-2024-STR-001-50
int mblen(const char* s, size_t n)
{
    mbstate_t st {};
    if (s == nullptr)
        return 0;
    const size_t rc = mbrtowc(nullptr, s, n, &st);
    if (rc == static_cast<size_t>(-1) || rc == static_cast<size_t>(-2))
        return -1;
    return static_cast<int>(rc);
}

/// @brief Decode one multibyte character from `s` into `pwc`.
/// @satisfies POSIX-2024-STR-001-50
int mbtowc(wchar_t* pwc, const char* s, size_t n)
{
    mbstate_t st {};
    if (s == nullptr)
        return 0;
    const size_t rc = mbrtowc(pwc, s, n, &st);
    if (rc == static_cast<size_t>(-1) || rc == static_cast<size_t>(-2))
        return -1;
    return static_cast<int>(rc);
}

/// @brief Encode wide character `wc` into multibyte buffer `s`.
/// @satisfies POSIX-2024-STR-001-50
int wctomb(char* s, wchar_t wc)
{
    mbstate_t st {};
    if (s == nullptr)
        return 0;
    const size_t rc = wcrtomb(s, wc, &st);
    return rc == static_cast<size_t>(-1) ? -1 : static_cast<int>(rc);
}

/// @brief Convert at most `nms` bytes from `*src` into wide buffer `dst`.
/// @satisfies POSIX-2024-STR-001-50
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
/// @satisfies POSIX-2024-STR-001-50
size_t mbsrtowcs(wchar_t* dst, const char** src, size_t len, mbstate_t* ps)
{
    return mbsnrtowcs(dst, src, static_cast<size_t>(-1), len, ps);
}

/// @brief Convert multibyte string `src` into wide buffer `dst`.
/// @satisfies POSIX-2024-STR-001-51
size_t mbstowcs(wchar_t* dst, const char* src, size_t len)
{
    mbstate_t st {};
    const char* cursor = src;
    return mbsrtowcs(dst, &cursor, len, &st);
}

/// @brief Convert at most `nwc` wide characters from `*src` into `dst`.
/// @satisfies POSIX-2024-STR-001-51
size_t wcsnrtombs(char* dst, const wchar_t** src, size_t nwc, size_t len, mbstate_t* ps)
{
    if (src == nullptr || *src == nullptr)
        return 0U;
    mbstate_t* statePtr = ps != nullptr ? ps : &g_defaultMbState;
    const wchar_t* p    = *src;
    size_t totalBytes   = 0U;
    char scratch[8] {};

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
/// @satisfies POSIX-2024-STR-001-51
size_t wcsrtombs(char* dst, const wchar_t** src, size_t len, mbstate_t* ps)
{
    return wcsnrtombs(dst, src, static_cast<size_t>(-1), len, ps);
}

/// @brief Convert wide string `src` into multibyte buffer `dst`.
/// @satisfies POSIX-2024-STR-001-51
size_t wcstombs(char* dst, const wchar_t* src, size_t len)
{
    mbstate_t st {};
    const wchar_t* cursor = src;
    return wcsrtombs(dst, &cursor, len, &st);
}

/// @brief Widen single-byte character `c` in initial shift state.
/// @satisfies POSIX-2024-STR-001-51
wint_t btowc(int c)
{
    if (c == EOF)
        return WEOF;
    const unsigned char uc = static_cast<unsigned char>(c);
    if (victorios::libc::locale_internal::activeLocale().mode == victorios::libc::LocaleMode::Utf8 && uc >= 0x80U)
        return WEOF;
    return static_cast<wint_t>(uc);
}

/// @brief Narrow wide character `c` to a single byte when representable.
/// @satisfies POSIX-2024-STR-001-51
int wctob(wint_t c)
{
    if (c == WEOF)
        return EOF;
    if (victorios::libc::locale_internal::activeLocale().mode == victorios::libc::LocaleMode::Utf8)
        return c < 0x80U ? static_cast<int>(c) : EOF;
    return c <= 0xFFU ? static_cast<int>(c) : EOF;
}

/// @brief Compute display column width of wide character `wc`.
/// @satisfies POSIX-2024-STR-001-51
int wcwidth(wchar_t wc)
{
    return victorios::libc::wcWidth(static_cast<uint32_t>(wc));
}

/// @brief Compute total display column width of up to `n` wide characters in `s`.
/// @satisfies POSIX-2024-STR-001-51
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
/// @satisfies POSIX-2024-STR-001-51
size_t wcslen(const wchar_t* s)
{
    return victorios::libc::wcsLen(s);
}

/// @brief Compute bounded length of wide string `s` up to `maxlen` wide characters.
/// @satisfies POSIX-2024-STR-001-51
size_t wcsnlen(const wchar_t* s, size_t maxlen)
{
    return victorios::libc::wcsNLen(s, maxlen);
}

/// @brief Compare wide strings `lhs` and `rhs`.
/// @satisfies POSIX-2024-STR-001-52
int wcscmp(const wchar_t* lhs, const wchar_t* rhs)
{
    return victorios::libc::wcsCmp(lhs, rhs);
}

/// @brief Test whether `ch` is a decimal digit under `locale`.
/// @param ch Unsigned character value or `EOF`.
/// @param locale Locale handle (unused for C classification).
/// @return Non-zero when decimal digit.
/// @satisfies POSIX-2024-STR-001-52
int isdigit_l(int ch, locale_t locale)
{
    (void)locale;
    return victorios::libc::isDigit(ch);
}

/// @brief Test whether `ch` is a hexadecimal digit under `locale`.
/// @param ch Unsigned character value or `EOF`.
/// @param locale Locale handle (unused for C classification).
/// @return Non-zero when hex digit.
/// @satisfies POSIX-2024-STR-001-52
int isxdigit_l(int ch, locale_t locale)
{
    (void)locale;
    return victorios::libc::isXdigit(ch);
}

} // extern "C"
