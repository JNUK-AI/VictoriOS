#ifndef _VICTORIOS_REGEX_H
#define _VICTORIOS_REGEX_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Enable `POSIX` Extended Regular Expression (`ERE`) syntax.
#define REG_EXTENDED (1 << 0)
/// @brief Perform case-insensitive regular expression matching.
#define REG_ICASE (1 << 1)
/// @brief Make anchors and dot respect newline boundaries.
#define REG_NEWLINE (1 << 2)
/// @brief Report match status without filling `pmatch` offsets.
#define REG_NOSUB (1 << 3)

/// @brief Do not match `^` at start of `string`.
#define REG_NOTBOL (1 << 0)
/// @brief Do not match `$` at end of `string`.
#define REG_NOTEOL (1 << 1)

/// @brief Pattern failed to match input string.
#define REG_NOMATCH 1
/// @brief Invalid regular expression syntax.
#define REG_BADPAT 2
/// @brief Memory allocation failed during compilation or execution.
#define REG_ESPACE 12
/// @brief `regcomp` error: invalid collating element.
#define REG_ECOLLATE 13
/// @brief `regcomp` error: invalid character class.
#define REG_ECTYPE 14
/// @brief `regcomp` error: trailing backslash.
#define REG_EBRACK 15
/// @brief `regcomp` error: invalid bracket expression.
#define REG_EPAREN 16
/// @brief `regcomp` error: bad repetition operator.
#define REG_EBRACE 17
/// @brief `regcomp` error: invalid range endpoint.
#define REG_BADBR 18
/// @brief `regcomp` error: invalid multibyte character.
#define REG_ERANGE 19
/// @brief `regcomp` error: invalid back reference.
#define REG_ESUBREG 20

/// @brief Signed byte offset type inside `regmatch_t`.
typedef int64_t regoff_t;

/// @brief Subexpression match byte range.
typedef struct {
    /// @brief Inclusive start byte offset, or `-1`.
    regoff_t rm_so;
    /// @brief Exclusive end byte offset, or `-1`.
    regoff_t rm_eo;
} regmatch_t;

/// @brief Compiled regular expression handle.
typedef struct {
    /// @brief Number of parenthesized subexpressions in compiled pattern.
    size_t re_nsub;
    /// @brief Opaque pointer to compiled `RegexProgram`.
    void* __impl;
} regex_t;

/// @brief Compile regular expression `pattern` into `preg`.
/// @param preg Output compiled regex handle.
/// @param pattern Null-terminated `BRE` or `ERE` pattern string.
/// @param cflags Compilation flags (`REG_EXTENDED`, `REG_ICASE`, `REG_NEWLINE`, `REG_NOSUB`).
/// @return Zero on success, or non-zero `REG_*` error code.
int regcomp(regex_t* preg, const char* pattern, int cflags);

/// @brief Execute compiled regex `preg` against `string`.
/// @param preg Compiled regex handle.
/// @param string Null-terminated input text.
/// @param nmatch Number of entries in `pmatch`.
/// @param pmatch Optional output match offset array.
/// @param eflags Execution flags (`REG_NOTBOL`, `REG_NOTEOL`).
/// @return Zero on match, or `REG_NOMATCH`.
int regexec(const regex_t* preg, const char* string, size_t nmatch, regmatch_t pmatch[], int eflags);

/// @brief Format human-readable message for regex error `errcode`.
/// @param errcode Error code returned by `regcomp` or `regexec`.
/// @param preg Compiled regex handle, or `NULL`.
/// @param errbuf Destination string buffer.
/// @param errbuf_size Byte capacity of `errbuf`.
/// @return Required buffer length including null terminator.
size_t regerror(int errcode, const regex_t* preg, char* errbuf, size_t errbuf_size);

/// @brief Free compiled resources held by `preg`.
/// @param preg Compiled regex handle.
void regfree(regex_t* preg);

/// @brief `regcomp` error: invalid escape sequence.
#define REG_EESCAPE 21

/// @brief `regcomp` error: invalid repetition count.
#define REG_BADRPT 22

#ifdef __cplusplus
}
#endif

#endif
