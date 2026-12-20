#ifndef _VICTORIOS_LANGINFO_H
#define _VICTORIOS_LANGINFO_H

#include <locale.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Locale information item selector type.
typedef int nl_item;

/// @brief Active character encoding name (`"ANSI_X3.4-1968"` or `"UTF-8"`).
#define CODESET 0
/// @brief Combined date and time format string.
#define D_T_FMT 1
/// @brief Date format string.
#define D_FMT 2
/// @brief Time format string.
#define T_FMT 3
/// @brief Twelve-hour clock time format string.
#define T_FMT_AMPM 4
/// @brief Ante meridiem string.
#define AM_STR 5
/// @brief Post meridiem string.
#define PM_STR 6

/// @brief Full Sunday weekday name.
#define DAY_1 7
/// @brief Full Monday weekday name.
#define DAY_2 8
/// @brief Full Tuesday weekday name.
#define DAY_3 9
/// @brief Full Wednesday weekday name.
#define DAY_4 10
/// @brief Full Thursday weekday name.
#define DAY_5 11
/// @brief Full Friday weekday name.
#define DAY_6 12
/// @brief Full Saturday weekday name.
#define DAY_7 13

/// @brief Abbreviated Sunday weekday name.
#define ABDAY_1 14
/// @brief Abbreviated Monday weekday name.
#define ABDAY_2 15
/// @brief Abbreviated Tuesday weekday name.
#define ABDAY_3 16
/// @brief Abbreviated Wednesday weekday name.
#define ABDAY_4 17
/// @brief Abbreviated Thursday weekday name.
#define ABDAY_5 18
/// @brief Abbreviated Friday weekday name.
#define ABDAY_6 19
/// @brief Abbreviated Saturday weekday name.
#define ABDAY_7 20

/// @brief Full January month name.
#define MON_1 21
/// @brief Full February month name.
#define MON_2 22
/// @brief Full March month name.
#define MON_3 23
/// @brief Full April month name.
#define MON_4 24
/// @brief Full fifth month name.
#define MON_5 25
/// @brief Full June month name.
#define MON_6 26
/// @brief Full July month name.
#define MON_7 27
/// @brief Full August month name.
#define MON_8 28
/// @brief Full September month name.
#define MON_9 29
/// @brief Full October month name.
#define MON_10 30
/// @brief Full November month name.
#define MON_11 31
/// @brief Full December month name.
#define MON_12 32

/// @brief Abbreviated January month name.
#define ABMON_1 33
/// @brief Abbreviated February month name.
#define ABMON_2 34
/// @brief Abbreviated March month name.
#define ABMON_3 35
/// @brief Abbreviated April month name.
#define ABMON_4 36
/// @brief Abbreviated fifth month name.
#define ABMON_5 37
/// @brief Abbreviated June month name.
#define ABMON_6 38
/// @brief Abbreviated July month name.
#define ABMON_7 39
/// @brief Abbreviated August month name.
#define ABMON_8 40
/// @brief Abbreviated September month name.
#define ABMON_9 41
/// @brief Abbreviated October month name.
#define ABMON_10 42
/// @brief Abbreviated November month name.
#define ABMON_11 43
/// @brief Abbreviated December month name.
#define ABMON_12 44

/// @brief Decimal radix separator character string.
#define RADIXCHAR 45
/// @brief Thousands grouping separator string.
#define THOUSEP 46
/// @brief Affirmative response regular expression.
#define YESEXPR 47
/// @brief Negative response regular expression.
#define NOEXPR 48
/// @brief Currency symbol string.
#define CRNCYSTR 49

/// @brief Query locale string property `item` for the current locale.
/// @param item Locale item constant (`CODESET` or `D_FMT`).
/// @return Static null-terminated string for `item`.
char* nl_langinfo(nl_item item);

/// @brief Query locale string property `item` using explicit locale object `locale`.
/// @param item Locale item constant.
/// @param locale Target locale handle.
/// @return Static null-terminated string for `item`.
char* nl_langinfo_l(nl_item item, locale_t locale);

/// @brief Era description string.
#define ERA 100
/// @brief Era date format string.
#define ERA_D_FMT 101
/// @brief Era date and time format string.
#define ERA_D_T_FMT 102
/// @brief Era time format string.
#define ERA_T_FMT 103
/// @brief Alternative digits for numeric formatting.
#define ALT_DIGITS 104

#ifdef __cplusplus
}
#endif

#endif
