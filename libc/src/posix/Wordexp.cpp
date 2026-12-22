#include "victorios/libc/StringOps.hpp"
#include "victorios/libc/WordexpOps.hpp"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <wordexp.h>

extern "C" {

/// @brief Perform shell-like word expansion on `words`.
/// @param words Input string with `$VAR` expansions and whitespace splitting.
/// @param pwordexp Output result container.
/// @param flags `WRDE_*` flags.
/// @return Zero on success, or a `WRDE_*` error code.
int wordexp(const char* words, wordexp_t* pwordexp, int flags)
{
    if (words == nullptr || pwordexp == nullptr)
        return WRDE_SYNTAX;
    const bool append = (flags & WRDE_APPEND) != 0;
    const bool reuse = (flags & WRDE_REUSE) != 0;
    const size_t reqOffs = (flags & WRDE_DOOFFS) != 0 ? pwordexp->we_offs : 0U;
    if (!append || reuse || pwordexp->we_wordv == nullptr) {
        (void)memset(pwordexp->__storage, 0, sizeof(pwordexp->__storage));
        (void)memset(pwordexp->__ptrs, 0, sizeof(pwordexp->__ptrs));
        pwordexp->we_wordc = 0U;
        pwordexp->we_offs = reqOffs;
        pwordexp->we_wordv = pwordexp->__ptrs;
    }

    victorios::libc::WordexpResult res { };
    const int splitRc = victorios::libc::wordexpSplitWords(words, res);
    if (splitRc != 0)
        return splitRc;

    // Expand variables inside each word.
    victorios::libc::WordexpResult expanded { };
    for (size_t w = 0U; w < res.count; ++w) {
        bool cmdSeen = false;
        if (victorios::libc::wordexpNewWord(expanded) != 0)
            return WRDE_NOSPACE;
        const int rc = victorios::libc::wordexpExpandVars(res.words[w], expanded, cmdSeen);
        if (rc != 0)
            return rc;
        if (cmdSeen && (flags & WRDE_NOCMD) != 0)
            return WRDE_CMDSUB;
    }

    const bool effectiveAppend = append && !reuse;
    const size_t offs = reqOffs;
    const size_t base = effectiveAppend ? pwordexp->we_wordc : 0U;
    constexpr size_t kMaxPtrSlots = victorios::libc::kMaxWordexpWords - 1U;
    if (offs > kMaxPtrSlots || base > kMaxPtrSlots - offs
        || expanded.count > kMaxPtrSlots - offs - base) {
        return WRDE_NOSPACE;
    }
    if (!effectiveAppend) {
        for (size_t i = 0U; i < offs; ++i)
            pwordexp->__ptrs[i] = nullptr;
    }
    for (size_t w = 0U; w < expanded.count; ++w) {
        char* dst = pwordexp->__storage + (offs + base + w) * victorios::libc::kMaxWordexpWord;
        const size_t len = victorios::libc::strLen(expanded.words[w]);
        if (len + 1U > victorios::libc::kMaxWordexpWord)
            return WRDE_NOSPACE;
        (void)victorios::libc::memCpy(dst, expanded.words[w], len + 1U);
        pwordexp->__ptrs[offs + base + w] = dst;
    }
    pwordexp->__ptrs[offs + base + expanded.count] = nullptr;
    pwordexp->we_wordc = base + expanded.count;
    pwordexp->we_wordv = pwordexp->__ptrs;
    pwordexp->we_offs = offs;
    return 0;
}

/// @brief Free a `wordexp_t` result.
/// @param pwordexp Result container to release.
void wordfree(wordexp_t* pwordexp)
{
    if (pwordexp == nullptr)
        return;
    pwordexp->we_wordc = 0U;
    pwordexp->we_wordv = nullptr;
    (void)memset(pwordexp->__ptrs, 0, sizeof(pwordexp->__ptrs));
}

} // namespace
