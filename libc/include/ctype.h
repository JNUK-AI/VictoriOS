#ifndef _VICTORIOS_CTYPE_H
#define _VICTORIOS_CTYPE_H

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Test whether `ch` is an alphanumeric character.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when alphanumeric.
int isalnum(int ch);
/// @brief Test whether `ch` is an alphabetic character.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when alphabetic.
int isalpha(int ch);
/// @brief Test whether `ch` fits in 7-bit ASCII.
/// @param ch Integer character code.
/// @return Non-zero when 7-bit ASCII.
int isascii(int ch);
/// @brief Map a character to the 7-bit ASCII range.
/// @param ch Character value.
/// @return The 7-bit ASCII value.
int toascii(int ch);
/// @brief Test whether `ch` is a blank character (`' '` or `'\t'`).
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when blank.
int isblank(int ch);
/// @brief Test whether `ch` is a control character.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when control character.
int iscntrl(int ch);
/// @brief Test whether `ch` is a decimal digit.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when decimal digit.
int isdigit(int ch);
/// @brief Test whether `ch` is a printable non-space character.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when graphic.
int isgraph(int ch);
/// @brief Test whether `ch` is a lowercase letter.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when lowercase.
int islower(int ch);
/// @brief Test whether `ch` is a printable character including space.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when printable.
int isprint(int ch);
/// @brief Test whether `ch` is a punctuation character.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when punctuation.
int ispunct(int ch);
/// @brief Test whether `ch` is a whitespace character.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when whitespace.
int isspace(int ch);
/// @brief Test whether `ch` is an uppercase letter.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when uppercase.
int isupper(int ch);
/// @brief Test whether `ch` is a hexadecimal digit.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when hex digit.
int isxdigit(int ch);
/// @brief Convert uppercase letter `ch` to lowercase.
/// @param ch Input character code.
/// @return Lowercase character or `ch`.
int tolower(int ch);
/// @brief Convert lowercase letter `ch` to uppercase.
/// @param ch Input character code.
/// @return Uppercase character or `ch`.
int toupper(int ch);

#ifndef _VICTORIOS_LOCALE_T_DEFINED
/// @brief Guard preventing duplicate `locale_t` definitions.
#define _VICTORIOS_LOCALE_T_DEFINED 1
/// @brief Opaque thread-local locale object handle.
typedef void* locale_t;
#endif

/// @brief Test whether `ch` is a decimal digit under `locale`.
/// @param ch Unsigned character value or `EOF`.
/// @param locale Locale handle (ignored for C classification).
/// @return Non-zero when decimal digit.
int isdigit_l(int ch, locale_t locale);

/// @brief Test whether `ch` is a hexadecimal digit under `locale`.
/// @param ch Unsigned character value or `EOF`.
/// @param locale Locale handle (ignored for C classification).
/// @return Non-zero when hex digit.
int isxdigit_l(int ch, locale_t locale);

#ifdef __cplusplus
}
#endif

#endif
