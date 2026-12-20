#ifndef _VICTORIOS_FNMATCH_H
#define _VICTORIOS_FNMATCH_H

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Return value when `string` does not match `pattern`.
#define FNM_NOMATCH 1
/// @brief Require slash in `string` to match slash explicitly in `pattern`.
#define FNM_PATHNAME (1 << 0)
/// @brief Disable backslash escaping in `pattern`.
#define FNM_NOESCAPE (1 << 1)
/// @brief Require leading period to match explicitly.
#define FNM_PERIOD (1 << 2)
/// @brief Perform case-insensitive wildcard matching.
#define FNM_CASEFOLD (1 << 4)

/// @brief Match `string` against shell wildcard `pattern`.
/// @param pattern Wildcard pattern string.
/// @param string Candidate filename or path string.
/// @param flags Bitwise combination of `FNM_*` flags.
/// @return Zero on match, or `FNM_NOMATCH`.
int fnmatch(const char* pattern, const char* string, int flags);

#ifdef __cplusplus
}
#endif

#endif
