#ifndef _VICTORIOS_LOCALE_H
#define _VICTORIOS_LOCALE_H
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Character classification and case conversion locale category.
#define LC_CTYPE 0
/// @brief Numeric formatting locale category.
#define LC_NUMERIC 1
/// @brief Date and time formatting locale category.
#define LC_TIME 2
/// @brief String collation order locale category.
#define LC_COLLATE 3
/// @brief Monetary formatting locale category.
#define LC_MONETARY 4
/// @brief Affirmative and negative response locale category.
#define LC_MESSAGES 5
/// @brief Combined category updating all locale facets.
#define LC_ALL 6

/// @brief Bitmask selecting `LC_CTYPE` in `newlocale`.
#define LC_CTYPE_MASK (1 << LC_CTYPE)
/// @brief Bitmask selecting `LC_NUMERIC` in `newlocale`.
#define LC_NUMERIC_MASK (1 << LC_NUMERIC)
/// @brief Bitmask selecting `LC_TIME` in `newlocale`.
#define LC_TIME_MASK (1 << LC_TIME)
/// @brief Bitmask selecting `LC_COLLATE` in `newlocale`.
#define LC_COLLATE_MASK (1 << LC_COLLATE)
/// @brief Bitmask selecting `LC_MONETARY` in `newlocale`.
#define LC_MONETARY_MASK (1 << LC_MONETARY)
/// @brief Bitmask selecting `LC_MESSAGES` in `newlocale`.
#define LC_MESSAGES_MASK (1 << LC_MESSAGES)
/// @brief Bitmask selecting every locale category in `newlocale`.
#define LC_ALL_MASK                                                                                                    \
    (LC_CTYPE_MASK | LC_NUMERIC_MASK | LC_TIME_MASK | LC_COLLATE_MASK | LC_MONETARY_MASK | LC_MESSAGES_MASK)

#ifndef _VICTORIOS_LOCALE_T_DEFINED
/// @brief Guard preventing duplicate `locale_t` definitions.
#define _VICTORIOS_LOCALE_T_DEFINED 1
/// @brief Opaque thread-local locale object handle.
typedef void* locale_t;
#endif

/// @brief Sentinel selecting the global process locale in `uselocale`.
#define LC_GLOBAL_LOCALE ((locale_t)(long)-1)

/// @brief Numeric and monetary formatting conventions returned by `localeconv`.
struct lconv {
    /// @brief Decimal-point character for non-monetary quantities.
    char* decimal_point;
    /// @brief Thousands separator for non-monetary quantities.
    char* thousands_sep;
    /// @brief Digit grouping rule string for non-monetary quantities.
    char* grouping;
    /// @brief International currency symbol.
    char* int_curr_symbol;
    /// @brief Local currency symbol.
    char* currency_symbol;
    /// @brief Decimal-point character for monetary quantities.
    char* mon_decimal_point;
    /// @brief Thousands separator for monetary quantities.
    char* mon_thousands_sep;
    /// @brief Digit grouping rule string for monetary quantities.
    char* mon_grouping;
    /// @brief Sign string for non-negative monetary values.
    char* positive_sign;
    /// @brief Sign string for negative monetary values.
    char* negative_sign;
    /// @brief Fractional digits for international monetary formatting.
    char int_frac_digits;
    /// @brief Fractional digits for local monetary formatting.
    char frac_digits;
    /// @brief Currency symbol placement before non-negative values.
    char p_cs_precedes;
    /// @brief Space separation for non-negative monetary values.
    char p_sep_by_space;
    /// @brief Currency symbol placement before negative values.
    char n_cs_precedes;
    /// @brief Space separation for negative monetary values.
    char n_sep_by_space;
    /// @brief Sign position for non-negative monetary values.
    char p_sign_posn;
    /// @brief Sign position for negative monetary values.
    char n_sign_posn;
    /// @brief International currency symbol placement for non-negative values.
    char int_p_cs_precedes;
    /// @brief International space separation for non-negative values.
    char int_p_sep_by_space;
    /// @brief International currency symbol placement for negative values.
    char int_n_cs_precedes;
    /// @brief International space separation for negative values.
    char int_n_sep_by_space;
    /// @brief International sign position for non-negative values.
    char int_p_sign_posn;
    /// @brief International sign position for negative values.
    char int_n_sign_posn;
};

/// @brief Query or set the process locale for `category`.
/// @param category Locale category (`LC_*`).
/// @param locale Locale name (`"C"`, `"POSIX"`, `"C.utf8"`, `"en_US.utf8"`, `""`, or `NULL`).
/// @return Active locale name string, or `NULL` when unsupported.
char* setlocale(int category, const char* locale);

/// @brief Return numeric and monetary formatting rules for the active locale.
/// @return Pointer to static `struct lconv`.
struct lconv* localeconv(void);

/// @brief Create or update a locale object for categories selected by `category_mask`.
/// @param category_mask Bitwise combination of `LC_*_MASK` flags.
/// @param locale Target locale name string.
/// @param base Existing locale object to copy, or `NULL`.
/// @return New `locale_t` handle, or `NULL` on error.
locale_t newlocale(int category_mask, const char* locale, locale_t base);

/// @brief Duplicate locale object `locobj`.
/// @param locobj Source locale object handle.
/// @return Duplicated `locale_t` handle, or `NULL`.
locale_t duplocale(locale_t locobj);

/// @brief Release locale object `locobj` allocated by `newlocale` or `duplocale`.
/// @param locobj Locale handle to free.
void freelocale(locale_t locobj);

/// @brief Set or query the calling thread active locale object.
/// @param newloc New `locale_t`, `LC_GLOBAL_LOCALE`, or `NULL` to query.
/// @return Previous thread `locale_t` handle.
locale_t uselocale(locale_t newloc);

#ifdef __cplusplus
}
#endif

#endif
