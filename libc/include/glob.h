#ifndef _VICTORIOS_GLOB_H
#define _VICTORIOS_GLOB_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Return immediately on directory read error.
#define GLOB_ERR (1 << 0)
/// @brief Append trailing slash to matching directories.
#define GLOB_MARK (1 << 1)
/// @brief Skip alphabetical sorting of matched pathnames.
#define GLOB_NOSORT (1 << 2)
/// @brief Reserve `gl_offs` leading `NULL` slots in `gl_pathv`.
#define GLOB_DOOFFS (1 << 3)
/// @brief Return literal `pattern` when no path matches.
#define GLOB_NOCHECK (1 << 4)
/// @brief Append results to previous `glob_t` contents.
#define GLOB_APPEND (1 << 5)
/// @brief Disable backslash escaping in `pattern`.
#define GLOB_NOESCAPE (1 << 6)
/// @brief Match leading period explicitly.
#define GLOB_PERIOD (1 << 7)

/// @brief Out of memory error from `glob`.
#define GLOB_NOSPACE 1
/// @brief Read aborted due to `GLOB_ERR` or error callback.
#define GLOB_ABORTED 2
/// @brief No pathnames matched `pattern`.
#define GLOB_NOMATCH 3

/// @brief Result container populated by `glob`.
typedef struct {
    /// @brief Count of matched pathnames excluding reserved `gl_offs` slots.
    size_t gl_pathc;
    /// @brief `NULL`-terminated array of matched pathname strings.
    char** gl_pathv;
    /// @brief Leading `NULL` slot count reserved under `GLOB_DOOFFS`.
    size_t gl_offs;
} glob_t;

/// @brief Expand wildcard `pattern` into matching pathnames inside `pglob`.
/// @param pattern Pathname wildcard pattern.
/// @param flags Bitwise combination of `GLOB_*` flags.
/// @param errfunc Optional error callback receiving `(epath, eerrno)`.
/// @param pglob Output `glob_t` result structure.
/// @return Zero on success, or `GLOB_NOMATCH`, `GLOB_NOSPACE`, or `GLOB_ABORTED`.
int glob(const char* pattern, int flags, int (*errfunc)(const char* epath, int eerrno), glob_t* pglob);

/// @brief Release pathname strings and pointer array allocated by `glob`.
/// @param pglob Target `glob_t` structure.
void globfree(glob_t* pglob);

#ifdef __cplusplus
}
#endif

#endif
