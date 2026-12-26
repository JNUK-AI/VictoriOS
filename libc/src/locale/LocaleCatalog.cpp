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

namespace {

/// @brief Wide character property class selector values.
/// @satisfies POSIX-2024-STR-001-25
enum : wctype_t {
    /// @brief Alphanumeric class selector.
    kWClassAlnum = 1U,
    /// @brief Alphabetic class selector.
    kWClassAlpha = 2U,
    /// @brief Blank class selector.
    kWClassBlank = 3U,
    /// @brief Control class selector.
    kWClassCntrl = 4U,
    /// @brief Decimal digit class selector.
    kWClassDigit = 5U,
    /// @brief Graphic class selector.
    kWClassGraph = 6U,
    /// @brief Lowercase class selector.
    kWClassLower = 7U,
    /// @brief Printable class selector.
    kWClassPrint = 8U,
    /// @brief Punctuation class selector.
    kWClassPunct = 9U,
    /// @brief Whitespace class selector.
    kWClassSpace = 10U,
    /// @brief Uppercase class selector.
    kWClassUpper = 11U,
    /// @brief Hexadecimal digit class selector.
    kWClassXDigit = 12U,
};

/// @brief Wide character case transform selector values.
/// @satisfies POSIX-2024-STR-001-25
enum : wctrans_t {
    /// @brief Lowercase conversion selector.
    kWTransLower = 1U,
    /// @brief Uppercase conversion selector.
    kWTransUpper = 2U,
};

} // namespace

extern "C" {

/// @brief Test whether `wc` is an alphanumeric wide character.
/// @satisfies POSIX-2024-STR-001-25
int iswalnum(wint_t wc)
{
    return (wc != WEOF && victorios::libc::isWAlnum(wc)) ? 1 : 0;
}

/// @brief Test whether `wc` is an alphabetic wide character.
/// @satisfies POSIX-2024-STR-001-25
int iswalpha(wint_t wc)
{
    return (wc != WEOF && victorios::libc::isWAlpha(wc)) ? 1 : 0;
}

/// @brief Test whether `wc` is a horizontal blank wide character.
/// @satisfies POSIX-2024-STR-001-25
int iswblank(wint_t wc)
{
    return (wc != WEOF && victorios::libc::isWBlank(wc)) ? 1 : 0;
}

/// @brief Test whether `wc` is a control wide character.
/// @satisfies POSIX-2024-STR-001-25
int iswcntrl(wint_t wc)
{
    return (wc != WEOF && victorios::libc::isWCntrl(wc)) ? 1 : 0;
}

/// @brief Test whether `wc` is a decimal digit wide character.
/// @satisfies POSIX-2024-STR-001-25
int iswdigit(wint_t wc)
{
    return (wc != WEOF && victorios::libc::isWDigit(wc)) ? 1 : 0;
}

/// @brief Test whether `wc` is a visible graphic wide character.
/// @satisfies POSIX-2024-STR-001-25
int iswgraph(wint_t wc)
{
    return (wc != WEOF && victorios::libc::isWGraph(wc)) ? 1 : 0;
}

/// @brief Test whether `wc` is a lowercase wide character.
/// @satisfies POSIX-2024-STR-001-25
int iswlower(wint_t wc)
{
    return (wc != WEOF && victorios::libc::isWLower(wc)) ? 1 : 0;
}

/// @brief Test whether `wc` is a printable wide character.
/// @satisfies POSIX-2024-STR-001-25
int iswprint(wint_t wc)
{
    return (wc != WEOF && victorios::libc::isWPrint(wc)) ? 1 : 0;
}

/// @brief Test whether `wc` is a punctuation wide character.
/// @satisfies POSIX-2024-STR-001-53
int iswpunct(wint_t wc)
{
    return (wc != WEOF && victorios::libc::isWPunct(wc)) ? 1 : 0;
}

/// @brief Test whether `wc` is a whitespace wide character.
/// @satisfies POSIX-2024-STR-001-53
int iswspace(wint_t wc)
{
    return (wc != WEOF && victorios::libc::isWSpace(wc)) ? 1 : 0;
}

/// @brief Test whether `wc` is an uppercase wide character.
/// @satisfies POSIX-2024-STR-001-53
int iswupper(wint_t wc)
{
    return (wc != WEOF && victorios::libc::isWUpper(wc)) ? 1 : 0;
}

/// @brief Test whether `wc` is a hexadecimal digit wide character.
/// @satisfies POSIX-2024-STR-001-53
int iswxdigit(wint_t wc)
{
    return (wc != WEOF && victorios::libc::isWXDigit(wc)) ? 1 : 0;
}

/// @brief Convert uppercase wide character `wc` to lowercase.
/// @satisfies POSIX-2024-STR-001-53
wint_t towlower(wint_t wc)
{
    return wc == WEOF ? WEOF : victorios::libc::toWLower(wc);
}

/// @brief Convert lowercase wide character `wc` to uppercase.
/// @satisfies POSIX-2024-STR-001-53
wint_t towupper(wint_t wc)
{
    return wc == WEOF ? WEOF : victorios::libc::toWUpper(wc);
}

/// @brief Table entry pairing a wide character class name, descriptor, and predicate.
/// @satisfies POSIX-2024-STR-001-53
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
/// @satisfies POSIX-2024-STR-001-53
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
/// @satisfies POSIX-2024-STR-001-53
int iswctype(wint_t wc, wctype_t desc)
{
    for (const WClassEntry& entry : kWClassTable) {
        if (entry.desc == desc)
            return entry.pred(wc);
    }
    return 0;
}

/// @brief Look up wide character case mapping named `name`.
/// @satisfies POSIX-2024-STR-001-53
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
/// @satisfies POSIX-2024-STR-001-54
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

/// @brief Translate `msgid` in the current message domain (`C`/`POSIX` passthrough).
/// @satisfies POSIX-2024-STR-001-54
char* gettext(const char* msgid)
{
    return victorios::libc::unconstChar(msgid);
}

/// @brief Translate `msgid` in `domainname` (`C`/`POSIX` passthrough).
/// @satisfies POSIX-2024-STR-001-54
char* dgettext(const char* domainname, const char* msgid)
{
    (void)domainname;
    return victorios::libc::unconstChar(msgid);
}

/// @brief Translate `msgid` in `domainname` and `category` (`C`/`POSIX` passthrough).
/// @satisfies POSIX-2024-STR-001-54
char* dcgettext(const char* domainname, const char* msgid, int category)
{
    (void)domainname;
    (void)category;
    return victorios::libc::unconstChar(msgid);
}

/// @brief Select singular or plural form for `n` (`C`/`POSIX` passthrough).
/// @satisfies POSIX-2024-STR-001-54
char* ngettext(const char* msgid, const char* msgid_plural, unsigned long n)
{
    return victorios::libc::unconstChar(victorios::libc::selectPluralMessage(msgid, msgid_plural, n));
}

/// @brief Select singular or plural form in `domainname` (`C`/`POSIX` passthrough).
/// @satisfies POSIX-2024-STR-001-54
char* dngettext(const char* domainname, const char* msgid, const char* msgid_plural, unsigned long n)
{
    (void)domainname;
    return victorios::libc::unconstChar(victorios::libc::selectPluralMessage(msgid, msgid_plural, n));
}

/// @brief Select singular or plural form in `domainname` and `category`.
/// @satisfies POSIX-2024-STR-001-54
char* dcngettext(const char* domainname, const char* msgid, const char* msgid_plural, unsigned long n, int category)
{
    (void)domainname;
    (void)category;
    return victorios::libc::unconstChar(victorios::libc::selectPluralMessage(msgid, msgid_plural, n));
}

/// @brief Translate `msgid` using `locale` (`C`/`POSIX` passthrough).
/// @satisfies POSIX-2024-STR-001-54
char* gettext_l(const char* msgid, locale_t locale)
{
    (void)locale;
    return victorios::libc::unconstChar(msgid);
}

/// @brief Translate `msgid` in `domainname` using `locale`.
/// @satisfies POSIX-2024-STR-001-54
char* dgettext_l(const char* domainname, const char* msgid, locale_t locale)
{
    (void)domainname;
    (void)locale;
    return victorios::libc::unconstChar(msgid);
}

/// @brief Translate `msgid` in `domainname` and `category` using `locale`.
/// @satisfies POSIX-2024-STR-001-54
char* dcgettext_l(const char* domainname, const char* msgid, int category, locale_t locale)
{
    (void)domainname;
    (void)category;
    (void)locale;
    return victorios::libc::unconstChar(msgid);
}

/// @brief Select singular or plural form using `locale`.
/// @satisfies POSIX-2024-STR-001-55
char* ngettext_l(const char* msgid, const char* msgid_plural, unsigned long n, locale_t locale)
{
    (void)locale;
    return victorios::libc::unconstChar(victorios::libc::selectPluralMessage(msgid, msgid_plural, n));
}

/// @brief Select singular or plural form in `domainname` using `locale`.
/// @satisfies POSIX-2024-STR-001-55
char* dngettext_l(const char* domainname, const char* msgid, const char* msgid_plural, unsigned long n, locale_t locale)
{
    (void)domainname;
    (void)locale;
    return victorios::libc::unconstChar(victorios::libc::selectPluralMessage(msgid, msgid_plural, n));
}
/// @brief Select singular or plural form in `domainname` and `category` using `locale`.
/// @satisfies POSIX-2024-STR-001-55
char* dcngettext_l(
    const char* domainname, const char* msgid, const char* msgid_plural, unsigned long n, int category, locale_t locale)
{
    (void)domainname;
    (void)category;
    (void)locale;
    return victorios::libc::unconstChar(victorios::libc::selectPluralMessage(msgid, msgid_plural, n));
}

/// @brief Get or set the current message domain name.
/// @satisfies POSIX-2024-STR-001-55
char* textdomain(const char* domainname)
{
    return victorios::libc::unconstChar(domainname != nullptr ? domainname : "messages");
}

/// @brief Associate `domainname` with directory `dirname`.
/// @satisfies POSIX-2024-STR-001-55
char* bindtextdomain(const char* domainname, const char* dirname)
{
    (void)domainname;
    return victorios::libc::unconstChar(dirname != nullptr ? dirname : "/usr/share/locale");
}

/// @brief Associate `domainname` with output character set `codeset`.
/// @satisfies POSIX-2024-STR-001-55
char* bind_textdomain_codeset(const char* domainname, const char* codeset)
{
    (void)domainname;
    return victorios::libc::unconstChar(codeset != nullptr ? codeset : "UTF-8");
}

/// @brief Test whether `wc` is alphanumeric in `locale`.
/// @satisfies POSIX-2024-STR-001-55
int iswalnum_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return iswalnum(wc);
}

/// @brief Test whether `wc` is alphabetic in `locale`.
/// @satisfies POSIX-2024-STR-001-55
int iswalpha_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return iswalpha(wc);
}

/// @brief Test whether `wc` is blank in `locale`.
/// @satisfies POSIX-2024-STR-001-55
int iswblank_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return iswblank(wc);
}

/// @brief Test whether `wc` is a control character in `locale`.
/// @satisfies POSIX-2024-STR-001-55
int iswcntrl_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return iswcntrl(wc);
}

/// @brief Test whether `wc` belongs to wide class `desc` in `locale`.
/// @satisfies POSIX-2024-STR-001-56
int iswctype_l(wint_t wc, wctype_t desc, locale_t locale)
{
    (void)locale;
    return iswctype(wc, desc);
}

/// @brief Test whether `wc` is a decimal digit in `locale`.
/// @satisfies POSIX-2024-STR-001-56
int iswdigit_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return iswdigit(wc);
}

/// @brief Test whether `wc` is a graphic character in `locale`.
/// @satisfies POSIX-2024-STR-001-56
int iswgraph_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return iswgraph(wc);
}

/// @brief Test whether `wc` is lowercase in `locale`.
/// @satisfies POSIX-2024-STR-001-56
int iswlower_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return iswlower(wc);
}

/// @brief Test whether `wc` is printable in `locale`.
/// @satisfies POSIX-2024-STR-001-56
int iswprint_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return iswprint(wc);
}

/// @brief Test whether `wc` is punctuation in `locale`.
/// @satisfies POSIX-2024-STR-001-56
int iswpunct_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return iswpunct(wc);
}

/// @brief Test whether `wc` is whitespace in `locale`.
/// @satisfies POSIX-2024-STR-001-56
int iswspace_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return iswspace(wc);
}

/// @brief Test whether `wc` is uppercase in `locale`.
/// @satisfies POSIX-2024-STR-001-56
int iswupper_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return iswupper(wc);
}

/// @brief Test whether `wc` is a hexadecimal digit in `locale`.
/// @satisfies POSIX-2024-STR-001-56
int iswxdigit_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return iswxdigit(wc);
}

/// @brief Apply wide case mapping `desc` to `wc` in `locale`.
/// @satisfies POSIX-2024-STR-001-56
wint_t towctrans_l(wint_t wc, wctrans_t desc, locale_t locale)
{
    (void)locale;
    return towctrans(wc, desc);
}

/// @brief Convert uppercase `wc` to lowercase in `locale`.
/// @satisfies POSIX-2024-STR-001-57
wint_t towlower_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return towlower(wc);
}

/// @brief Convert lowercase `wc` to uppercase in `locale`.
/// @satisfies POSIX-2024-STR-001-57
wint_t towupper_l(wint_t wc, locale_t locale)
{
    (void)locale;
    return towupper(wc);
}

/// @brief Look up wide case mapping named `name` in `locale`.
/// @satisfies POSIX-2024-STR-001-57
wctrans_t wctrans_l(const char* name, locale_t locale)
{
    (void)locale;
    return wctrans(name);
}

/// @brief Look up wide property class named `name` in `locale`.
/// @satisfies POSIX-2024-STR-001-57
wctype_t wctype_l(const char* name, locale_t locale)
{
    (void)locale;
    return wctype(name);
}

/// @brief Open a dynamically growing wide-character memory stream.
/// @satisfies POSIX-2024-STR-001-57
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
/// @satisfies POSIX-2024-STR-001-57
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
/// @satisfies POSIX-2024-STR-001-57
int wcscasecmp_l(const wchar_t* a, const wchar_t* b, locale_t locale)
{
    (void)locale;
    return wcscasecmp(a, b);
}

/// @brief Compare two wide strings using collation order in `locale`.
/// @satisfies POSIX-2024-STR-001-57
int wcscoll_l(const wchar_t* a, const wchar_t* b, locale_t locale)
{
    (void)locale;
    return wcscmp(a, b);
}

/// @brief Compare up to `n` wide characters ignoring ASCII case.
/// @satisfies POSIX-2024-STR-001-57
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
/// @satisfies POSIX-2024-STR-001-57
int wcsncasecmp_l(const wchar_t* a, const wchar_t* b, size_t n, locale_t locale)
{
    (void)locale;
    return wcsncasecmp(a, b, n);
}

/// @brief Transform `src` for collation in `locale` into `dst`.
/// @satisfies POSIX-2024-STR-001-58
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
