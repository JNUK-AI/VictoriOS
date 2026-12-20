#ifndef _VICTORIOS_WORDEXP_H
#define _VICTORIOS_WORDEXP_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief `WRDE_NOCMD` flag: reject command substitution.
#define WRDE_NOCMD 0x01
/// @brief `WRDE_UNDEF` flag: report undefined variables.
#define WRDE_UNDEF 0x02
/// @brief `WRDE_APPEND` flag: append words to a previous expansion.
#define WRDE_APPEND 0x04
/// @brief `WRDE_DOOFS` flag: start word storage at offset `we_offs`.
#define WRDE_DOOFS 0x08
/// @brief `WRDE_SHOWERR` flag: print shell error messages on stderr.
#define WRDE_SHOWERR 0x10
/// @brief `WRDE_APPEND` flag: append to a previous result.
#define WRDE_APPEND 0x04
/// @brief `WRDE_DOOFFS` flag: use `we_offs` leading slots.
#define WRDE_DOOFFS 0x08
/// @brief `WRDE_REUSE` flag: reuse the previous `wordexp_t`.
#define WRDE_REUSE 0x10

/// @brief `WRDE_NOSPACE` error: out of memory.
#define WRDE_NOSPACE 1
/// @brief `WRDE_BADCHAR` error: unquoted special character.
#define WRDE_BADCHAR 2
/// @brief `WRDE_BADVAL` error: undefined variable with `WRDE_UNDEF`.
#define WRDE_BADVAL 3
/// @brief `WRDE_CMDSUB` error: command substitution with `WRDE_NOCMD`.
#define WRDE_CMDSUB 4
/// @brief `WRDE_SYNTAX` error: shell syntax error.
#define WRDE_SYNTAX 5

/// @brief Word-expansion result mirroring `wordexp_t`.
typedef struct {
    /// @brief Expanded word vector (`we_wordv`); `we_wordv[0]` points into storage.
    char** we_wordv;
    /// @brief Word count (`we_wordc`).
    size_t we_wordc;
    /// @brief Reserved leading slots (`we_offs`).
    size_t we_offs;
    /// @brief Inline storage for up to 64 words of 256 bytes.
    char __storage[64 * 256];
    /// @brief Pointers into `__storage`.
    char* __ptrs[64];
} wordexp_t;

/// @brief Perform shell-like word expansion on `words`.
/// @param words Input string with expansions.
/// @param pwordexp Output result container.
/// @param flags `WRDE_*` flags.
/// @return Zero on success, or a `WRDE_*` error code.
int wordexp(const char* words, wordexp_t* pwordexp, int flags);

/// @brief Free a `wordexp_t` result.
/// @param pwordexp Result container to release.
void wordfree(wordexp_t* pwordexp);

#ifdef __cplusplus
}
#endif

#endif
