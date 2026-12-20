#ifndef _VICTORIOS_WCTYPE_H
#define _VICTORIOS_WCTYPE_H

#include <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Wide character property class identifier.
typedef unsigned int wctype_t;

/// @brief Wide character case mapping descriptor.
typedef unsigned int wctrans_t;

/// @brief Test whether `wc` is an alphanumeric wide character.
/// @param wc Wide character (`wint_t`).
/// @return Non-zero when alphanumeric, or `0`.
int iswalnum(wint_t wc);
/// @brief Test whether `wc` is an alphabetic wide character.
/// @param wc Wide character (`wint_t`).
/// @return Non-zero when alphabetic, or `0`.
int iswalpha(wint_t wc);
/// @brief Test whether `wc` is a horizontal blank wide character.
/// @param wc Wide character (`wint_t`).
/// @return Non-zero when blank, or `0`.
int iswblank(wint_t wc);
/// @brief Test whether `wc` is a control wide character.
/// @param wc Wide character (`wint_t`).
/// @return Non-zero when control, or `0`.
int iswcntrl(wint_t wc);
/// @brief Test whether `wc` is a decimal digit wide character.
/// @param wc Wide character (`wint_t`).
/// @return Non-zero when decimal digit, or `0`.
int iswdigit(wint_t wc);
/// @brief Test whether `wc` is a visible graphic wide character.
/// @param wc Wide character (`wint_t`).
/// @return Non-zero when graphic, or `0`.
int iswgraph(wint_t wc);
/// @brief Test whether `wc` is a lowercase wide character.
/// @param wc Wide character (`wint_t`).
/// @return Non-zero when lowercase, or `0`.
int iswlower(wint_t wc);
/// @brief Test whether `wc` is a printable wide character.
/// @param wc Wide character (`wint_t`).
/// @return Non-zero when printable, or `0`.
int iswprint(wint_t wc);
/// @brief Test whether `wc` is a punctuation wide character.
/// @param wc Wide character (`wint_t`).
/// @return Non-zero when punctuation, or `0`.
int iswpunct(wint_t wc);
/// @brief Test whether `wc` is a whitespace wide character.
/// @param wc Wide character (`wint_t`).
/// @return Non-zero when whitespace, or `0`.
int iswspace(wint_t wc);
/// @brief Test whether `wc` is an uppercase wide character.
/// @param wc Wide character (`wint_t`).
/// @return Non-zero when uppercase, or `0`.
int iswupper(wint_t wc);
/// @brief Test whether `wc` is a hexadecimal digit wide character.
/// @param wc Wide character (`wint_t`).
/// @return Non-zero when hexadecimal digit, or `0`.
int iswxdigit(wint_t wc);

/// @brief Convert uppercase wide character `wc` to lowercase.
/// @param wc Wide character (`wint_t`).
/// @return Lowercase wide character, or `wc` unchanged.
wint_t towlower(wint_t wc);
/// @brief Convert lowercase wide character `wc` to uppercase.
/// @param wc Wide character (`wint_t`).
/// @return Uppercase wide character, or `wc` unchanged.
wint_t towupper(wint_t wc);

/// @brief Look up wide character property class named `name`.
/// @param name Class name (`"alpha"`, `"digit"`, or `"space"`).
/// @return Property descriptor, or `0` when unknown.
wctype_t wctype(const char* name);
/// @brief Test whether `wc` belongs to wide character class `desc`.
/// @param wc Wide character (`wint_t`).
/// @param desc Property descriptor returned by `wctype`.
/// @return Non-zero when `wc` matches `desc`, or `0`.
int iswctype(wint_t wc, wctype_t desc);
/// @brief Look up wide character case mapping named `name`.
/// @param name Mapping name (`"tolower"` or `"toupper"`).
/// @return Mapping descriptor, or `0` when unknown.
wctrans_t wctrans(const char* name);
/// @brief Apply wide character case mapping `desc` to `wc`.
/// @param wc Wide character (`wint_t`).
/// @param desc Mapping descriptor returned by `wctrans`.
/// @return Transformed wide character.
wint_t towctrans(wint_t wc, wctrans_t desc);

/// @brief Test whether `wc` is alphanumeric in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Non-zero when alphanumeric, or `0`.
int iswalnum_l(wint_t wc, locale_t locale);
/// @brief Test whether `wc` is alphabetic in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Non-zero when alphabetic, or `0`.
int iswalpha_l(wint_t wc, locale_t locale);
/// @brief Test whether `wc` is blank in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Non-zero when blank, or `0`.
int iswblank_l(wint_t wc, locale_t locale);
/// @brief Test whether `wc` is a control character in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Non-zero when control, or `0`.
int iswcntrl_l(wint_t wc, locale_t locale);
/// @brief Test whether `wc` belongs to wide class `desc` in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param desc Property descriptor returned by `wctype_l`.
/// @param locale Locale handle.
/// @return Non-zero when `wc` matches `desc`, or `0`.
int iswctype_l(wint_t wc, wctype_t desc, locale_t locale);
/// @brief Test whether `wc` is a decimal digit in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Non-zero when decimal digit, or `0`.
int iswdigit_l(wint_t wc, locale_t locale);
/// @brief Test whether `wc` is a graphic character in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Non-zero when graphic, or `0`.
int iswgraph_l(wint_t wc, locale_t locale);
/// @brief Test whether `wc` is lowercase in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Non-zero when lowercase, or `0`.
int iswlower_l(wint_t wc, locale_t locale);
/// @brief Test whether `wc` is printable in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Non-zero when printable, or `0`.
int iswprint_l(wint_t wc, locale_t locale);
/// @brief Test whether `wc` is punctuation in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Non-zero when punctuation, or `0`.
int iswpunct_l(wint_t wc, locale_t locale);
/// @brief Test whether `wc` is whitespace in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Non-zero when whitespace, or `0`.
int iswspace_l(wint_t wc, locale_t locale);
/// @brief Test whether `wc` is uppercase in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Non-zero when uppercase, or `0`.
int iswupper_l(wint_t wc, locale_t locale);
/// @brief Test whether `wc` is a hexadecimal digit in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Non-zero when hexadecimal digit, or `0`.
int iswxdigit_l(wint_t wc, locale_t locale);
/// @brief Apply wide case mapping `desc` to `wc` in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param desc Mapping descriptor returned by `wctrans_l`.
/// @param locale Locale handle.
/// @return Transformed wide character.
wint_t towctrans_l(wint_t wc, wctrans_t desc, locale_t locale);
/// @brief Convert uppercase `wc` to lowercase in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Lowercase wide character, or `wc` unchanged.
wint_t towlower_l(wint_t wc, locale_t locale);
/// @brief Convert lowercase `wc` to uppercase in `locale`.
/// @param wc Wide character (`wint_t`).
/// @param locale Locale handle.
/// @return Uppercase wide character, or `wc` unchanged.
wint_t towupper_l(wint_t wc, locale_t locale);
/// @brief Look up wide case mapping named `name` in `locale`.
/// @param name Mapping name (`"tolower"` or `"toupper"`).
/// @param locale Locale handle.
/// @return Mapping descriptor, or `0` when unknown.
wctrans_t wctrans_l(const char* name, locale_t locale);
/// @brief Look up wide property class named `name` in `locale`.
/// @param name Class name string.
/// @param locale Locale handle.
/// @return Property descriptor, or `0` when unknown.
wctype_t wctype_l(const char* name, locale_t locale);

#ifdef __cplusplus
}
#endif

#endif
