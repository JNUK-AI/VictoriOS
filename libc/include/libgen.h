#ifndef _VICTORIOS_LIBGEN_H
#define _VICTORIOS_LIBGEN_H

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Return parent directory component of `path`.
/// @param path Mutable pathname string, or `NULL`.
/// @return Pointer to directory component string.
char* dirname(char* path);

/// @brief Return final filename component of `path`.
/// @param path Mutable pathname string, or `NULL`.
/// @return Pointer to filename component string.
char* basename(char* path);

#ifdef __cplusplus
}
#endif

#endif
