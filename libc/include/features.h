#ifndef _VICTORIOS_FEATURES_H
#define _VICTORIOS_FEATURES_H

/// @brief Major version of `victorios` `libc`.
#define __VICTORIOS_LIBC__ 1

#if defined(_GNU_SOURCE) && !defined(_DEFAULT_SOURCE)
/// @brief `_GNU_SOURCE` implies `_DEFAULT_SOURCE` extensions.
#define _DEFAULT_SOURCE 1
#endif

#if !defined(_POSIX_C_SOURCE) && !defined(_XOPEN_SOURCE) && !defined(__STRICT_ANSI__)
/// @brief Enabled when the caller selects default headers without strict standard flags.
#define _VICTORIOS_DEFAULT_EXTENSIONS 1
#endif

#ifndef _POSIX_C_SOURCE
#if defined(_XOPEN_SOURCE) && (_XOPEN_SOURCE < 800)
/// @brief Issue 7 `POSIX.1-2008` feature-test macro implied by `_XOPEN_SOURCE < 800`.
#define _POSIX_C_SOURCE 200809L
#else
/// @brief Default `POSIX.1-2024` (Issue 8) feature-test macro.
#define _POSIX_C_SOURCE 202405L
#endif
#endif
#ifndef _XOPEN_SOURCE
/// @brief Default `XSI` (Issue 8) feature-test macro.
#define _XOPEN_SOURCE 800
#endif
#ifndef _POSIX_SOURCE
/// @brief Legacy `POSIX.1` feature-test macro.
#define _POSIX_SOURCE 1
#endif

#if defined(_DEFAULT_SOURCE) || defined(_VICTORIOS_DEFAULT_EXTENSIONS) || (_POSIX_C_SOURCE < 202405L)                  \
    || (_XOPEN_SOURCE < 800)
/// @brief Guard enabling interfaces removed in `POSIX.1-2024` (Issue 8).
#define _VICTORIOS_LEGACY_ISSUE7 1
#endif

#endif
