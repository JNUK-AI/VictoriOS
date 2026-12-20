#ifndef _VICTORIOS_LIBINTL_H
#define _VICTORIOS_LIBINTL_H

#include <locale.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Translate `msgid` in the current message domain (`C`/`POSIX` passthrough).
/// @param msgid Source message string.
/// @return Translated string pointer (equal to `msgid` in the `C` locale).
char* gettext(const char* msgid);

/// @brief Translate `msgid` in `domainname` (`C`/`POSIX` passthrough).
/// @param domainname Domain name, or `NULL`.
/// @param msgid Source message string.
/// @return Translated string pointer.
char* dgettext(const char* domainname, const char* msgid);

/// @brief Translate `msgid` in `domainname` and `category` (`C`/`POSIX` passthrough).
/// @param domainname Domain name, or `NULL`.
/// @param msgid Source message string.
/// @param category Locale category.
/// @return Translated string pointer.
char* dcgettext(const char* domainname, const char* msgid, int category);

/// @brief Select singular or plural form for `n` (`C`/`POSIX` passthrough).
/// @param msgid Singular form string.
/// @param msgid_plural Plural form string.
/// @param n Item count.
/// @return `msgid` when `n == 1`, otherwise `msgid_plural`.
char* ngettext(const char* msgid, const char* msgid_plural, unsigned long n);

/// @brief Select singular or plural form in `domainname` (`C`/`POSIX` passthrough).
/// @param domainname Domain name, or `NULL`.
/// @param msgid Singular form string.
/// @param msgid_plural Plural form string.
/// @param n Item count.
/// @return `msgid` when `n == 1`, otherwise `msgid_plural`.
char* dngettext(const char* domainname, const char* msgid, const char* msgid_plural,
    unsigned long n);

/// @brief Select singular or plural form in `domainname` and `category`.
/// @param domainname Domain name, or `NULL`.
/// @param msgid Singular form string.
/// @param msgid_plural Plural form string.
/// @param n Item count.
/// @param category Locale category.
/// @return `msgid` when `n == 1`, otherwise `msgid_plural`.
char* dcngettext(const char* domainname, const char* msgid, const char* msgid_plural,
    unsigned long n, int category);

/// @brief Translate `msgid` using `locale` (`C`/`POSIX` passthrough).
/// @param msgid Source message string.
/// @param locale Locale handle.
/// @return Translated string pointer.
char* gettext_l(const char* msgid, locale_t locale);

/// @brief Translate `msgid` in `domainname` using `locale`.
/// @param domainname Domain name, or `NULL`.
/// @param msgid Source message string.
/// @param locale Locale handle.
/// @return Translated string pointer.
char* dgettext_l(const char* domainname, const char* msgid, locale_t locale);

/// @brief Translate `msgid` in `domainname` and `category` using `locale`.
/// @param domainname Domain name, or `NULL`.
/// @param msgid Source message string.
/// @param category Locale category.
/// @param locale Locale handle.
/// @return Translated string pointer.
char* dcgettext_l(const char* domainname, const char* msgid, int category, locale_t locale);

/// @brief Select singular or plural form using `locale`.
/// @param msgid Singular form string.
/// @param msgid_plural Plural form string.
/// @param n Item count.
/// @param locale Locale handle.
/// @return `msgid` when `n == 1`, otherwise `msgid_plural`.
char* ngettext_l(const char* msgid, const char* msgid_plural, unsigned long n, locale_t locale);

/// @brief Select singular or plural form in `domainname` using `locale`.
/// @param domainname Domain name, or `NULL`.
/// @param msgid Singular form string.
/// @param msgid_plural Plural form string.
/// @param n Item count.
/// @param locale Locale handle.
/// @return `msgid` when `n == 1`, otherwise `msgid_plural`.
char* dngettext_l(const char* domainname, const char* msgid, const char* msgid_plural,
    unsigned long n, locale_t locale);

/// @brief Select singular or plural form in `domainname` and `category` using `locale`.
/// @param domainname Domain name, or `NULL`.
/// @param msgid Singular form string.
/// @param msgid_plural Plural form string.
/// @param n Item count.
/// @param category Locale category.
/// @param locale Locale handle.
/// @return `msgid` when `n == 1`, otherwise `msgid_plural`.
char* dcngettext_l(const char* domainname, const char* msgid, const char* msgid_plural,
    unsigned long n, int category, locale_t locale);

/// @brief Get or set the current message domain name.
/// @param domainname New domain name, or `NULL` to query.
/// @return Active domain name string.
char* textdomain(const char* domainname);

/// @brief Associate `domainname` with directory `dirname`.
/// @param domainname Domain name.
/// @param dirname Directory path, or `NULL` to query.
/// @return Directory path string.
char* bindtextdomain(const char* domainname, const char* dirname);

/// @brief Associate `domainname` with output character set `codeset`.
/// @param domainname Domain name.
/// @param codeset Character set name, or `NULL` to query.
/// @return Character set name string.
char* bind_textdomain_codeset(const char* domainname, const char* codeset);

#ifdef __cplusplus
}
#endif

#endif
