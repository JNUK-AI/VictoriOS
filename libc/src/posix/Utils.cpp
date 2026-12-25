#include "../ipc/IpcClient.hpp"
#include "victorios/libc/PatternOps.hpp"
#include "victorios/libc/SyslogOps.hpp"

#include <dirent.h>
#include <errno.h>
#include <fnmatch.h>
#include <getopt.h>
#include <glob.h>
#include <grp.h>
#include <libgen.h>
#include <limits.h>
#include <pwd.h>
#include <regex.h>
#include <sched.h>
#include <signal.h>
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <syslog.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>

namespace {

/// @brief Intra-argument cursor for `getopt` short-option clustering.
int g_getoptNextChar = 0;
/// @brief Active syslog mask (`0xFF` allows all priorities).
int g_syslogMask = 0xFF;
/// @brief Active syslog options bitmask.
int g_syslogOpts = 0;
/// @brief Static syslog tag buffer.
char g_syslogIdent[64] { };
/// @brief Active `/etc/passwd` enumeration stream.
FILE* g_pwFile = nullptr;
/// @brief Active `/etc/group` enumeration stream.
FILE* g_grFile = nullptr;

/// @brief Compare two C strings for `qsort` inside `glob`.
/// @param a First string pointer element.
/// @param b Second string pointer element.
/// @return Negative, zero, or positive lexicographical order.
int cmpGlobPaths(const void* a, const void* b) noexcept
{
    const char* sa = *static_cast<const char* const*>(a);
    const char* sb = *static_cast<const char* const*>(b);
    return strcmp(sa, sb);
}

/// @brief Dynamic string vector helper for `glob`.
struct GlobVec {
    /// @brief Array of heap-allocated path strings.
    char** items { nullptr };
    /// @brief Active element count.
    size_t count { 0U };
    /// @brief Allocated pointer capacity.
    size_t cap { 0U };
    /// @brief Leading `NULL` slot count (`gl_offs`).
    size_t offs { 0U };

    /// @brief Append one heap-duplicated string `s` to `items`.
    /// @param s Null-terminated pathname string.
    /// @return True on success, or false on allocation failure.
    bool push(const char* s) noexcept
    {
        if (offs + count + 2U > cap) {
            const size_t newCap = cap == 0U ? (offs + 16U) : (cap * 2U);
            // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
            auto** next = static_cast<char**>(realloc(items, newCap * sizeof(char*)));
            if (next == nullptr)
                return false;
            if (cap == 0U) {
                for (size_t i = 0U; i < offs; ++i)
                    next[i] = nullptr;
            }
            items = next;
            cap   = newCap;
        }
        char* copy = strdup(s);
        if (copy == nullptr)
            return false;
        items[offs + count] = copy;
        ++count;
        items[offs + count] = nullptr;
        return true;
    }
};

/// @brief Test whether string `s` contains unescaped glob wildcard metacharacters.
/// @param s Pattern slice.
/// @param noEscape True when `GLOB_NOESCAPE` is set.
/// @return True when `*`, `?`, or `[` appears unescaped.
bool hasWildcard(const char* s, bool noEscape) noexcept
{
    while (*s != '\0') {
        if (!noEscape && *s == '\\' && s[1] != '\0') {
            s += 2;
            continue;
        }
        if (*s == '*' || *s == '?' || *s == '[')
            return true;
        ++s;
    }
    return false;
}

/// @brief Callback type for `glob` error reporting.
using GlobErrFn = int (*)(const char*, int);

/// @brief Context passed down recursive `globWalk` calls.
struct GlobCtx {
    /// @brief `GLOB_*` option bitmask.
    int flags;
    /// @brief Derived `FNM_*` option bitmask.
    int fnmFlags;
    /// @brief True when `GLOB_NOESCAPE` is set.
    bool noEscape;
    /// @brief Optional error callback.
    GlobErrFn errfunc;
    /// @brief Output pathname vector.
    GlobVec* vec;
};

/// @brief Append a trailing slash to `full` when `GLOB_MARK` is set and the path is a directory.
/// @param full Mutable pathname buffer.
/// @param cap Capacity of `full` in bytes.
/// @param mode File mode from `stat`/`lstat`.
/// @param flags `GLOB_*` flags.
void maybeMarkGlobDir(char* full, size_t cap, mode_t mode, int flags) noexcept
{
    if ((flags & GLOB_MARK) == 0 || !S_ISDIR(mode))
        return;
    const size_t l = strlen(full);
    if (l + 2U <= cap && (l == 0U || full[l - 1U] != '/')) {
        full[l]      = '/';
        full[l + 1U] = '\0';
    }
}

/// @brief Handle a failed `opendir` during glob traversal.
/// @param openPath Directory path that failed to open.
/// @param ctx Active glob traversal context.
/// @return `GLOB_ABORTED` when traversal must stop, else `0`.
int handleGlobOpenErr(const char* openPath, const GlobCtx& ctx) noexcept
{
    if (ctx.errfunc != nullptr && ctx.errfunc(openPath, errno) != 0)
        return GLOB_ABORTED;
    return (ctx.flags & GLOB_ERR) != 0 ? GLOB_ABORTED : 0;
}

/// @brief Test whether glob matching skips a directory entry name.
/// @param name Directory entry name.
/// @return True for `.` or `..`.
bool isDotEntry(const char* name) noexcept
{
    return strcmp(name, ".") == 0 || strcmp(name, "..") == 0;
}

/// @brief Match a non-wildcard leaf path against `dirPrefix`.
/// @param dirPrefix Current directory prefix.
/// @param pattern Literal leaf filename.
/// @param ctx Active glob traversal context.
/// @return Zero on success, or `GLOB_NOSPACE`.
int globWalkLiteralLeaf(const char* dirPrefix, const char* pattern, const GlobCtx& ctx) noexcept
{
    char full[PATH_MAX] { };
    snprintf(full, sizeof(full), "%s%s", dirPrefix, pattern);
    struct stat st { };
    if (lstat(full, &st) == 0) {
        maybeMarkGlobDir(full, sizeof(full), st.st_mode, ctx.flags);
        if (!ctx.vec->push(full))
            return GLOB_NOSPACE;
    }
    return 0;
}

/// @brief Match a leaf pattern (containing no slash) against `dirPrefix`.
/// @param dirPrefix Current directory prefix.
/// @param pattern Leaf pattern string.
/// @param ctx Active glob traversal context.
/// @return Zero on success, or `GLOB_NOSPACE` / `GLOB_ABORTED`.
int globWalkLeaf(const char* dirPrefix, const char* pattern, const GlobCtx& ctx) noexcept
{
    if (!hasWildcard(pattern, ctx.noEscape))
        return globWalkLiteralLeaf(dirPrefix, pattern, ctx);
    const char* openPath = dirPrefix[0] != '\0' ? dirPrefix : ".";
    DIR* dir             = opendir(openPath);
    if (dir == nullptr)
        return handleGlobOpenErr(openPath, ctx);
    struct dirent* ent = nullptr;
    while ((ent = readdir(dir)) != nullptr) {
        if (isDotEntry(ent->d_name) || fnmatch(pattern, ent->d_name, ctx.fnmFlags) != 0)
            continue;
        char full[PATH_MAX] { };
        snprintf(full, sizeof(full), "%s%s", dirPrefix, ent->d_name);
        if ((ctx.flags & GLOB_MARK) != 0) {
            struct stat st { };
            if (stat(full, &st) == 0)
                maybeMarkGlobDir(full, sizeof(full), st.st_mode, ctx.flags);
        }
        if (!ctx.vec->push(full)) {
            closedir(dir);
            return GLOB_NOSPACE;
        }
    }
    closedir(dir);
    return 0;
}

/// @brief Recursively expand a glob pattern under `dirPrefix`.
int globWalk(const char* dirPrefix, const char* pattern, const GlobCtx& ctx) noexcept;

/// @brief Traverse subdirectories matching wildcard segment `seg` and recurse on `rest`.
/// @param dirPrefix Current directory prefix.
/// @param seg Wildcard directory segment.
/// @param rest Remaining pattern after the slash.
/// @param ctx Active glob traversal context.
/// @return Zero on success, or `GLOB_NOSPACE` / `GLOB_ABORTED`.
int globWalkWildcardDir(const char* dirPrefix, const char* seg, const char* rest, const GlobCtx& ctx) noexcept
{
    const char* openPath = dirPrefix[0] != '\0' ? dirPrefix : ".";
    DIR* dir             = opendir(openPath);
    if (dir == nullptr)
        return handleGlobOpenErr(openPath, ctx);
    struct dirent* ent = nullptr;
    while ((ent = readdir(dir)) != nullptr) {
        if (isDotEntry(ent->d_name) || fnmatch(seg, ent->d_name, ctx.fnmFlags) != 0)
            continue;
        char nextPrefix[PATH_MAX] { };
        snprintf(nextPrefix, sizeof(nextPrefix), "%s%s/", dirPrefix, ent->d_name);
        struct stat st { };
        if (stat(nextPrefix, &st) == 0 && S_ISDIR(st.st_mode)) {
            const int rc = globWalk(nextPrefix, rest, ctx);
            if (rc != 0) {
                closedir(dir);
                return rc;
            }
        }
    }
    closedir(dir);
    return 0;
}

/// @brief Expand `pattern` into `ctx.vec` starting from base directory `dirPrefix`.
/// @param dirPrefix Current directory prefix (empty or ending with slash `/`).
/// @param pattern Remaining pattern path.
/// @param ctx Active glob traversal context.
/// @return Zero on success, or `GLOB_NOSPACE` / `GLOB_ABORTED`.
int globWalk(const char* dirPrefix, const char* pattern, const GlobCtx& ctx) noexcept
{
    if (dirPrefix[0] == '\0' && pattern[0] == '/') {
        size_t slashes = 0U;
        while (pattern[slashes] == '/')
            ++slashes;
        return globWalk("/", pattern + slashes, ctx);
    }
    const char* slash = strchr(pattern, '/');
    if (slash == nullptr)
        return globWalkLeaf(dirPrefix, pattern, ctx);

    char seg[256] { };
    const size_t segLen = static_cast<size_t>(slash - pattern);
    if (segLen >= sizeof(seg))
        return GLOB_NOSPACE;
    memcpy(seg, pattern, segLen);
    seg[segLen]      = '\0';
    const char* rest = slash + 1;
    while (*rest == '/')
        ++rest;

    if (!hasWildcard(seg, ctx.noEscape)) {
        char nextPrefix[PATH_MAX] { };
        snprintf(nextPrefix, sizeof(nextPrefix), "%s%s/", dirPrefix, seg);
        return globWalk(nextPrefix, rest, ctx);
    }
    return globWalkWildcardDir(dirPrefix, seg, rest, ctx);
}

/// @brief Parse one colon-delimited `/etc/passwd` line into `pwd` and `buf`.
/// @param line Mutable line buffer.
/// @param pwd Output `passwd` structure.
/// @param buf String storage buffer.
/// @param buflen Byte capacity of `buf`.
/// @return True when parsed cleanly and strings fit in `buf`.
bool parsePasswdLine(const char* line, struct passwd* pwd, char* buf, size_t buflen) noexcept
{
    if (line == nullptr || line[0] == '\0' || line[0] == '#')
        return false;
    const size_t n = strlen(line);
    if (n + 1U > buflen)
        return false;
    memcpy(buf, line, n + 1U);
    if (n > 0U && buf[n - 1U] == '\n')
        buf[n - 1U] = '\0';

    char* fields[7] { };
    char* cur = buf;
    for (int i = 0; i < 7; ++i) {
        fields[i] = cur;
        if (i < 6) {
            char* colon = strchr(cur, ':');
            if (colon == nullptr)
                return false;
            *colon = '\0';
            cur    = colon + 1;
        }
    }
    pwd->pw_name   = fields[0];
    pwd->pw_passwd = fields[1];
    pwd->pw_uid    = static_cast<uid_t>(strtoul(fields[2], nullptr, 10));
    pwd->pw_gid    = static_cast<gid_t>(strtoul(fields[3], nullptr, 10));
    pwd->pw_gecos  = fields[4];
    pwd->pw_dir    = fields[5];
    pwd->pw_shell  = fields[6];
    return true;
}

/// @brief Split a colon-delimited string into `count` mutable fields in place.
/// @param buf Mutable null-terminated line buffer.
/// @param fields Output array of field pointers.
/// @param count Number of expected fields.
/// @return True when all `count` fields were found.
bool splitColonFields(char* buf, char** fields, int count) noexcept
{
    char* cur = buf;
    for (int i = 0; i < count; ++i) {
        fields[i] = cur;
        if (i + 1 < count) {
            char* colon = strchr(cur, ':');
            if (colon == nullptr)
                return false;
            *colon = '\0';
            cur    = colon + 1;
        }
    }
    return true;
}

/// @brief Parse one colon-delimited `/etc/group` line into `grp` and `buf`.
/// @param line Mutable line buffer.
/// @param grp Output `group` structure.
/// @param buf String storage buffer.
/// @param buflen Byte capacity of `buf`.
/// @return True when parsed cleanly and strings fit in `buf`.
bool parseGroupLine(const char* line, struct group* grp, char* buf, size_t buflen) noexcept
{
    if (line == nullptr || line[0] == '\0' || line[0] == '#')
        return false;
    const size_t n = strlen(line);
    if (n + 1U + 16U * sizeof(char*) > buflen)
        return false;
    memcpy(buf, line, n + 1U);
    if (n > 0U && buf[n - 1U] == '\n')
        buf[n - 1U] = '\0';

    char* fields[4] { };
    if (!splitColonFields(buf, fields, 4))
        return false;
    const uintptr_t aligned
        = (__builtin_bit_cast(uintptr_t, buf + n + 1U) + sizeof(char*) - 1U) & ~(sizeof(char*) - 1U);
    auto** memArr   = __builtin_bit_cast(char**, aligned);
    size_t memCount = 0U;
    char* m         = fields[3];
    while (*m != '\0' && memCount < 15U) {
        memArr[memCount++] = m;
        char* comma        = strchr(m, ',');
        if (comma == nullptr)
            break;
        *comma = '\0';
        m      = comma + 1;
    }
    memArr[memCount] = nullptr;

    grp->gr_name   = fields[0];
    grp->gr_passwd = fields[1];
    grp->gr_gid    = static_cast<gid_t>(strtoul(fields[2], nullptr, 10));
    grp->gr_mem    = memArr;
    return true;
}

/// @brief Shared static `passwd` record storage for non-reentrant calls.
struct passwd g_pwStatic { };
/// @brief Shared static string buffer for non-reentrant `passwd` lookups.
char g_pwBuf[256] { };
/// @brief Shared static `group` record storage for non-reentrant calls.
struct group g_grStatic { };
/// @brief Shared static string buffer for non-reentrant `group` lookups.
char g_grBuf[256] { };

} // namespace

extern "C" {

/// @brief Argument string for current option, or `NULL`.
char* optarg = nullptr;
/// @brief Index of next `argv` element to process.
int optind = 1;
/// @brief Non-zero to print error messages to `stderr`.
int opterr = 1;
/// @brief Unrecognized option character encountered by `getopt`.
int optopt = '?';

/// @brief Parse short and long command-line options in `argv`.
/// @param argc Argument count.
/// @param argv Argument vector.
/// @param optstring Short option specification string.
/// @param longopts `NULL`-terminated array of `struct option`.
/// @param longindex Optional output pointer receiving matched long option index.
/// @return Option character, `0` when `flag` is set, `'?'`, `':'`, or `-1`.
int getopt_long(int argc, char* const argv[], const char* optstring, const struct option* longopts, int* longindex)
{
    victorios::libc::GetoptState st { optind, opterr, optopt, nullptr, g_getoptNextChar };
    const victorios::libc::GetoptRequest req { argc, argv, optstring,
        static_cast<const victorios::libc::GetoptOption*>(static_cast<const void*>(longopts)), longindex };
    const int rc     = victorios::libc::getoptStep(req, st);
    optind           = st.optind;
    opterr           = st.opterr;
    optopt           = st.optopt;
    optarg           = st.optarg;
    g_getoptNextChar = st.nextCharOffset;
    return rc;
}

/// @brief Parse short command-line options in `argv`.
/// @param argc Argument count.
/// @param argv Argument vector.
/// @param optstring Short option specification string.
/// @return Option character, `'?'`, `':'`, or `-1`.
int getopt(int argc, char* const argv[], const char* optstring)
{
    return getopt_long(argc, argv, optstring, nullptr, nullptr);
}

/// @brief Parse short and single-dash long options in `argv`.
/// @param argc Argument count.
/// @param argv Argument vector.
/// @param optstring Short option specification string.
/// @param longopts `NULL`-terminated array of `struct option`.
/// @param longindex Optional output pointer receiving matched long option index.
/// @return Option character, `0` when `flag` is set, `'?'`, `':'`, or `-1`.
int getopt_long_only(int argc, char* const argv[], const char* optstring, const struct option* longopts, int* longindex)
{
    return getopt_long(argc, argv, optstring, longopts, longindex);
}

/// @brief Match `string` against shell wildcard `pattern`.
/// @param pattern Wildcard pattern string.
/// @param string Candidate filename or path string.
/// @param flags Bitwise combination of `FNM_*` flags.
/// @return Zero on match, or `FNM_NOMATCH`.
int fnmatch(const char* pattern, const char* string, int flags)
{
    return victorios::libc::fnMatch(pattern, string, flags) == 0 ? 0 : FNM_NOMATCH;
}

/// @brief Seed `vec` from an existing `glob_t` when `GLOB_APPEND` is requested.
/// @param pglob Existing glob state.
/// @param vec Output vector to populate.
/// @return True on success, or false on allocation failure.
static bool globImportExisting(glob_t* pglob, GlobVec& vec) noexcept
{
    const size_t totalPrev = vec.offs + pglob->gl_pathc;
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    vec.items = static_cast<char**>(calloc(totalPrev + 16U, sizeof(char*)));
    if (vec.items == nullptr)
        return false;
    vec.cap = totalPrev + 16U;
    for (size_t i = 0U; i < totalPrev; ++i)
        vec.items[i] = pglob->gl_pathv[i];
    vec.count = pglob->gl_pathc;
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    free(pglob->gl_pathv);
    return true;
}

/// @brief Finalise `glob` result vector with `GLOB_NOCHECK` and sorting.
/// @param pattern Original pattern string.
/// @param flags `GLOB_*` flags.
/// @param startCount Match count before this walk.
/// @param vec Output pathname vector.
/// @return Zero on success, or `GLOB_NOMATCH` / `GLOB_NOSPACE`.
static int globFinalise(const char* pattern, int flags, size_t startCount, GlobVec& vec) noexcept
{
    if (vec.count == startCount) {
        if ((flags & GLOB_NOCHECK) == 0)
            return GLOB_NOMATCH;
        if (!vec.push(pattern))
            return GLOB_NOSPACE;
    }
    if ((flags & GLOB_NOSORT) == 0 && vec.count > startCount + 1U)
        qsort(vec.items + vec.offs + startCount, vec.count - startCount, sizeof(char*), cmpGlobPaths);
    return 0;
}

/// @brief Expand wildcard `pattern` into matching pathnames inside `pglob`.
/// @param pattern Pathname wildcard pattern.
/// @param flags Bitwise combination of `GLOB_*` flags.
/// @param errfunc Optional error callback receiving `(epath, eerrno)`.
/// @param pglob Output `glob_t` result structure.
/// @return Zero on success, or `GLOB_NOMATCH`, `GLOB_NOSPACE`, or `GLOB_ABORTED`.
int glob(const char* pattern, int flags, GlobErrFn errfunc, glob_t* pglob)
{
    if (pattern == nullptr || pglob == nullptr)
        return GLOB_ABORTED;
    GlobVec vec { };
    vec.offs = (flags & GLOB_DOOFFS) != 0 ? pglob->gl_offs : 0U;
    if ((flags & GLOB_APPEND) != 0 && pglob->gl_pathv != nullptr && !globImportExisting(pglob, vec))
        return GLOB_NOSPACE;

    const size_t startCount = vec.count;
    const bool noEscape     = (flags & GLOB_NOESCAPE) != 0;
    const int fnmFlags      = (noEscape ? FNM_NOESCAPE : 0) | ((flags & GLOB_PERIOD) != 0 ? FNM_PERIOD : 0);
    const GlobCtx ctx { flags, fnmFlags, noEscape, errfunc, &vec };
    int rc = globWalk("", pattern, ctx);
    if (rc == 0)
        rc = globFinalise(pattern, flags, startCount, vec);
    pglob->gl_pathc = vec.count;
    pglob->gl_pathv = vec.items;
    return rc;
}

/// @brief Release pathname strings and pointer array allocated by `glob`.
/// @param pglob Target `glob_t` structure.
void globfree(glob_t* pglob)
{
    if (pglob == nullptr || pglob->gl_pathv == nullptr)
        return;
    for (size_t i = 0U; i < pglob->gl_pathc; ++i) {
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        free(pglob->gl_pathv[pglob->gl_offs + i]);
    }
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    free(pglob->gl_pathv);
    pglob->gl_pathv = nullptr;
    pglob->gl_pathc = 0U;
}

/// @brief Compile regular expression `pattern` into `preg`.
/// @param preg Output compiled regex handle.
/// @param pattern Null-terminated `BRE` or `ERE` pattern string.
/// @param cflags Compilation flags (`REG_EXTENDED`, `REG_ICASE`, `REG_NEWLINE`, `REG_NOSUB`).
/// @return Zero on success, or non-zero `REG_*` error code.
int regcomp(regex_t* preg, const char* pattern, int cflags)
{
    if (preg == nullptr || pattern == nullptr)
        return REG_BADPAT;
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    auto* prog = static_cast<victorios::libc::RegexProgram*>(malloc(sizeof(victorios::libc::RegexProgram)));
    if (prog == nullptr)
        return REG_ESPACE;
    const int rc = victorios::libc::compileRegex(*prog, pattern, cflags, MB_CUR_MAX > 1U);
    if (rc != 0) {
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        free(prog);
        return rc;
    }
    preg->re_nsub = prog->subCount;
    preg->__impl  = prog;
    return 0;
}

/// @brief Execute compiled regex `preg` against `string`.
/// @param preg Compiled regex handle.
/// @param string Null-terminated input text.
/// @param nmatch Number of entries in `pmatch`.
/// @param pmatch Optional output match offset array.
/// @param eflags Execution flags (`REG_NOTBOL`, `REG_NOTEOL`).
/// @return Zero on match, or `REG_NOMATCH`.
int regexec(const regex_t* preg, const char* string, size_t nmatch, regmatch_t pmatch[], int eflags)
{
    if (preg == nullptr || preg->__impl == nullptr || string == nullptr)
        return REG_NOMATCH;
    const auto* prog = static_cast<const victorios::libc::RegexProgram*>(preg->__impl);
    victorios::libc::RegexMatch local[victorios::libc::kMaxRegexGroups] { };
    const size_t cap = nmatch < victorios::libc::kMaxRegexGroups ? nmatch : victorios::libc::kMaxRegexGroups;
    const int rc     = victorios::libc::execRegex(*prog, string, cap, local, eflags);
    if (rc != 0)
        return REG_NOMATCH;
    if ((prog->cflags & REG_NOSUB) == 0 && pmatch != nullptr && nmatch > 0U) {
        for (size_t i = 0U; i < nmatch; ++i) {
            if (i < cap) {
                pmatch[i].rm_so = local[i].rmSo;
                pmatch[i].rm_eo = local[i].rmEo;
            } else {
                pmatch[i].rm_so = -1;
                pmatch[i].rm_eo = -1;
            }
        }
    }
    return 0;
}

/// @brief Format human-readable message for regex error `errcode`.
/// @param errcode Error code returned by `regcomp` or `regexec`.
/// @param preg Compiled regex handle, or `NULL`.
/// @param errbuf Destination string buffer.
/// @param errbuf_size Byte capacity of `errbuf`.
/// @return Required buffer length including null terminator.
size_t regerror(int errcode, const regex_t* preg, char* errbuf, size_t errbuf_size)
{
    (void)preg;
    const char* msg = "Regex error";
    if (errcode == 0)
        msg = "Success";
    else if (errcode == REG_NOMATCH)
        msg = "No match";
    else if (errcode == REG_BADPAT)
        msg = "Invalid regular expression";
    else if (errcode == REG_ESPACE)
        msg = "Memory exhausted";
    const size_t len = strlen(msg);
    if (errbuf != nullptr && errbuf_size > 0U) {
        const size_t copy = len < (errbuf_size - 1U) ? len : (errbuf_size - 1U);
        memcpy(errbuf, msg, copy);
        errbuf[copy] = '\0';
    }
    return len + 1U;
}

/// @brief Free compiled resources held by `preg`.
/// @param preg Compiled regex handle.
void regfree(regex_t* preg)
{
    if (preg == nullptr)
        return;
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    free(preg->__impl);
    preg->__impl  = nullptr;
    preg->re_nsub = 0U;
}

/// @brief Return parent directory component of `path`.
/// @param path Mutable pathname string, or `NULL`.
/// @return Pointer to directory component string.
char* dirname(char* path)
{
    static char sDot[]   = ".";
    static char sSlash[] = "/";
    if (path == nullptr || path[0] == '\0')
        return sDot;
    size_t len = strlen(path);
    while (len > 1U && path[len - 1U] == '/')
        path[--len] = '\0';
    if (len == 1U && path[0] == '/')
        return sSlash;
    while (len > 0U && path[len - 1U] != '/')
        --len;
    if (len == 0U)
        return sDot;
    while (len > 1U && path[len - 1U] == '/')
        --len;
    path[len] = '\0';
    return path;
}

/// @brief Return final filename component of `path`.
/// @param path Mutable pathname string, or `NULL`.
/// @return Pointer to filename component string.
char* basename(char* path)
{
    static char sDot[]   = ".";
    static char sSlash[] = "/";
    if (path == nullptr || path[0] == '\0')
        return sDot;
    size_t len = strlen(path);
    while (len > 1U && path[len - 1U] == '/')
        path[--len] = '\0';
    if (len == 1U && path[0] == '/')
        return sSlash;
    size_t start = len;
    while (start > 0U && path[start - 1U] != '/')
        --start;
    return path + start;
}

/// @brief Open system logger connection with program tag `ident`.
/// @param ident Prefix identifier string, or `NULL`.
/// @param option Bitwise combination of `LOG_*` option flags.
/// @param facility Default facility code (`LOG_*`).
void openlog(const char* ident, int option, int facility)
{
    (void)facility;
    g_syslogOpts = option;
    if (ident != nullptr) {
        strncpy(g_syslogIdent, ident, sizeof(g_syslogIdent) - 1U);
        g_syslogIdent[sizeof(g_syslogIdent) - 1U] = '\0';
    } else {
        g_syslogIdent[0] = '\0';
    }
}

/// @brief Emit a formatted system log message using a variadic argument list.
/// @param priority Priority and optional facility code.
/// @param format `printf`-style format string.
/// @param ap Variadic argument list.
void vsyslog(int priority, const char* format,
    va_list ap) // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
{
    if (!victorios::libc::syslogMaskAllows(g_syslogMask, priority) || format == nullptr)
        return;
    char body[512] { };
    // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
    (void)vsnprintf(body, sizeof(body), format, ap);
    body[sizeof(body) - 1U] = '\0';

    struct timespec ts { };
    (void)clock_gettime(CLOCK_REALTIME, &ts);
    struct tm tmv { };
    (void)gmtime_r(&ts.tv_sec, &tmv);
    char line[victorios::libc::kSyslogLineMax] { };
    const victorios::libc::SyslogRecord rec { priority, tmv.tm_mon + 1, tmv.tm_mday, tmv.tm_hour, tmv.tm_min,
        tmv.tm_sec, g_syslogIdent, static_cast<uint64_t>(getpid()), (g_syslogOpts & LOG_PID) != 0, body };
    const size_t n = victorios::libc::formatSyslogLine(line, sizeof(line) - 2U, rec);
    if (n > 0U) {
        line[n]      = '\n';
        line[n + 1U] = '\0';
        victorios::libc::detail::appendSyslogLine(line);
    }
    if ((g_syslogOpts & LOG_PERROR) != 0) {
        if (g_syslogIdent[0] != '\0')
            fprintf(stderr, "%s: ", g_syslogIdent);
        fprintf(stderr, "%s\n", body);
    }
}

/// @brief Emit a formatted system log message at `priority`.
/// @param priority Priority and optional facility code.
/// @param format `printf`-style format string.
void syslog(int priority, const char* format, ...)
{
    // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
    va_list ap;
    va_start(ap, format);
    vsyslog(priority, format, ap);
    va_end(ap);
}

/// @brief Close active system logger connection.
void closelog(void)
{
    g_syslogIdent[0] = '\0';
}

/// @brief Set log priority mask and return previous mask.
/// @param mask New priority bitmask, or `0` to query.
/// @return Previous priority bitmask.
int setlogmask(int mask)
{
    const int prev = g_syslogMask;
    if (mask != 0)
        g_syslogMask = mask;
    return prev;
}

/// @brief Query the `SCHED_RR` round-robin quantum for a process.
/// @param pid Target process id, or zero for the calling process.
/// @param tp Output time quantum (10 kernel ticks = 100 ms).
/// @return Zero on success, or `-1`.
int sched_rr_get_interval(pid_t pid, struct timespec* tp)
{
    if (tp == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (pid != 0 && kill(pid, 0) != 0)
        return -1;
    tp->tv_sec  = 0;
    tp->tv_nsec = 100000000L;
    return 0;
}

/// @brief Yield processor to another runnable thread.
/// @return Zero on success, or `-1`.
int sched_yield(void)
{
    (void)victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::Yield), 0ULL, 0ULL, 0ULL);
    return 0;
}

/// @brief Validate a scheduling policy and priority pair against POSIX ranges.
/// @param policy Scheduling policy (`SCHED_*`).
/// @param prio Requested priority value.
/// @return True when the pair is valid for the policy.
bool schedPolicyPrioValid(int policy, int prio) noexcept
{
    if (policy == SCHED_FIFO || policy == SCHED_RR || policy == SCHED_SPORADIC)
        return prio >= sched_get_priority_min(policy) && prio <= sched_get_priority_max(policy);
    if (policy == SCHED_OTHER)
        return prio == 0;
    if (policy == SCHED_BATCH)
        return prio >= 0 && prio <= 99;
    return false;
}

/// @brief Test whether a `timespec` holds non-negative normalised fields.
/// @param ts Time interval to validate.
/// @return True when seconds are non-negative and nanoseconds are below one billion.
bool schedTimespecValid(const struct timespec& ts) noexcept
{
    return ts.tv_sec >= 0 && ts.tv_nsec >= 0 && ts.tv_nsec < 1000000000L;
}

/// @brief Test whether `policy` is a privileged real-time scheduling policy.
/// @param policy Scheduling policy (`SCHED_*`).
/// @return True for `SCHED_FIFO`, `SCHED_RR`, or `SCHED_SPORADIC`.
bool schedPolicyIsRealtime(int policy) noexcept
{
    return policy == SCHED_FIFO || policy == SCHED_RR || policy == SCHED_SPORADIC;
}

/// @brief Test whether all sporadic-server fields in `param` are zero.
/// @param param Scheduling parameter block.
/// @return True when all `sched_ss_*` fields are zero.
bool schedSporadicAllZero(const struct sched_param& param) noexcept
{
    return param.sched_ss_low_priority == 0 && param.sched_ss_high_priority == 0
        && param.sched_ss_repl_period.tv_sec == 0 && param.sched_ss_repl_period.tv_nsec == 0
        && param.sched_ss_init_budget.tv_sec == 0 && param.sched_ss_init_budget.tv_nsec == 0
        && param.sched_ss_max_repl == 0;
}

/// @brief Validate sporadic-server fields of a `sched_param` for `SCHED_SPORADIC`.
/// @param param Parameter block to check.
/// @return True when all `sched_ss_*` fields are within their allowed ranges.
bool schedSporadicParamValid(const struct sched_param& param) noexcept
{
    const int lo = sched_get_priority_min(SCHED_SPORADIC);
    const int hi = sched_get_priority_max(SCHED_SPORADIC);
    if (param.sched_ss_low_priority < lo || param.sched_ss_low_priority > hi)
        return false;
    if (param.sched_ss_high_priority < lo || param.sched_ss_high_priority > hi)
        return false;
    if (!schedTimespecValid(param.sched_ss_repl_period) || !schedTimespecValid(param.sched_ss_init_budget))
        return false;
    if (param.sched_ss_repl_period.tv_sec < param.sched_ss_init_budget.tv_sec
        || (param.sched_ss_repl_period.tv_sec == param.sched_ss_init_budget.tv_sec
            && param.sched_ss_repl_period.tv_nsec < param.sched_ss_init_budget.tv_nsec))
        return false;
    return param.sched_ss_max_repl >= 1 && param.sched_ss_max_repl <= SS_REPL_MAX;
}

/// @brief Check if the caller can query or change `pid`.
/// @param pid Target process id, or zero for the calling process.
/// @return True when allowed, false with `errno = EPERM` for a non-root caller targeting another process.
bool schedPidAllowed(pid_t pid) noexcept
{
    if (pid == 0 || pid == getpid())
        return true;
    if (geteuid() != 0) {
        errno = EPERM;
        return false;
    }
    return true;
}

/// @brief Validate target process ID existence and caller privilege for scheduling updates.
/// @param pid Target process identifier, or zero for self.
/// @param policy Target scheduling policy.
/// @return True when permitted, or false with `errno` set.
bool schedCanModify(pid_t pid, int policy) noexcept
{
    if ((pid != 0 && kill(pid, 0) != 0) || !schedPidAllowed(pid))
        return false;
    if (geteuid() != 0 && schedPolicyIsRealtime(policy)) {
        errno = EPERM;
        return false;
    }
    return true;
}

/// @brief Validate scheduling policy and parameter block for `sched_setscheduler`.
/// @param policy Scheduling policy (`SCHED_*`).
/// @param param Optional parameter block.
/// @return True when valid, or false with `errno = EINVAL`.
bool schedValidatePolicyParam(int policy, const struct sched_param* param) noexcept
{
    const int prio = (param != nullptr) ? param->sched_priority : 0;
    if (!schedPolicyPrioValid(policy, prio) && !(policy == SCHED_SPORADIC && prio == 0)) {
        errno = EINVAL;
        return false;
    }
    if (policy == SCHED_SPORADIC && param != nullptr && !schedSporadicAllZero(*param)
        && !schedSporadicParamValid(*param)) {
        errno = EINVAL;
        return false;
    }
    return true;
}

/// @brief Set scheduling policy and parameters for a process.
/// @param pid Target process id, or zero for the calling process.
/// @param policy Scheduling policy (`SCHED_*`).
/// @param param Priority parameter.
/// @return Zero on success, or `-1`.
int sched_setscheduler(pid_t pid, int policy, const struct sched_param* param)
{
    if (!schedValidatePolicyParam(policy, param) || !schedCanModify(pid, policy))
        return -1;
    const int prio = (param != nullptr) ? param->sched_priority : 0;
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::SetScheduler,
        static_cast<uint64_t>(pid), static_cast<uint64_t>(policy), static_cast<uint64_t>(prio), rep);
    if (rc < 0LL || rep.regs[0] != 0ULL) {
        errno = victorios::libc::toErrno(rc < 0LL ? rc : static_cast<int64_t>(rep.regs[0]));
        return -1;
    }
    return 0;
}

/// @brief Query scheduling policy for a process.
/// @param pid Target process id, or zero for the calling process.
/// @return Scheduling policy, or `-1`.
int sched_getscheduler(pid_t pid)
{
    if (pid != 0 && kill(pid, 0) != 0) {
        errno = ESRCH;
        return -1;
    }
    if (!schedPidAllowed(pid))
        return -1;
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::GetScheduler, static_cast<uint64_t>(pid), 0ULL, 0ULL, rep);
    if (rc < 0LL || rep.regs[0] >= 0x8000000000000000ULL) {
        errno = victorios::libc::toErrno(rc < 0LL ? rc : static_cast<int64_t>(rep.regs[0]));
        return -1;
    }
    return static_cast<int>(static_cast<int64_t>(rep.regs[0]));
}

/// @brief Set scheduling parameters for a process.
/// @param pid Target process id, or zero for the calling process.
/// @param param Priority parameter.
/// @return Zero on success, or `-1`.
int sched_setparam(pid_t pid, const struct sched_param* param)
{
    if (param == nullptr) {
        errno = EINVAL;
        return -1;
    }
    const int policy = sched_getscheduler(pid);
    if (policy < 0)
        return -1;
    if (!schedPolicyPrioValid(policy, param->sched_priority)
        || (policy == SCHED_SPORADIC && !schedSporadicParamValid(*param))) {
        errno = EINVAL;
        return -1;
    }
    if (!schedCanModify(pid, policy))
        return -1;
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::SetParam,
        static_cast<uint64_t>(pid), static_cast<uint64_t>(param->sched_priority), 0ULL, rep);
    if (rc < 0LL || rep.regs[0] != 0ULL) {
        errno = victorios::libc::toErrno(rc < 0LL ? rc : static_cast<int64_t>(rep.regs[0]));
        return -1;
    }
    return 0;
}

/// @brief Query scheduling parameters for a process.
/// @param pid Target process id, or zero for the calling process.
/// @param param Output priority parameter.
/// @return Zero on success, or `-1`.
int sched_getparam(pid_t pid, struct sched_param* param)
{
    if (param == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (pid != 0 && kill(pid, 0) != 0)
        return -1;
    if (!schedPidAllowed(pid))
        return -1;
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::GetParam, static_cast<uint64_t>(pid), 0ULL, 0ULL, rep);
    if (rc < 0LL || rep.regs[0] != 0ULL) {
        errno = victorios::libc::toErrno(rc < 0LL ? rc : static_cast<int64_t>(rep.regs[0]));
        return -1;
    }
    memset(param, 0, sizeof(*param));
    param->sched_priority = static_cast<int>(static_cast<int64_t>(rep.regs[1]));
    return 0;
}

/// @brief Query `CPU` affinity mask for process `pid`.
/// @param pid Target process `PID`, or `0` for caller.
/// @param cpusetsize Byte size of `mask`.
/// @param mask Output `cpu_set_t` buffer.
/// @return Zero on success, or `-1`.
int sched_getaffinity(pid_t pid, size_t cpusetsize, cpu_set_t* mask)
{
    (void)pid;
    if (mask == nullptr || cpusetsize < sizeof(cpu_set_t)) {
        errno = EINVAL;
        return -1;
    }
    memset(mask, 0, cpusetsize);
    CPU_SET(0U, mask);
    return 0;
}

/// @brief Update `CPU` affinity mask for process `pid`.
/// @param pid Target process `PID`, or `0` for caller.
/// @param cpusetsize Byte size of `mask`.
/// @param mask Input `cpu_set_t` mask.
/// @return Zero on success, or `-1`.
int sched_setaffinity(pid_t pid, size_t cpusetsize, const cpu_set_t* mask)
{
    (void)pid;
    if (mask == nullptr || cpusetsize < sizeof(cpu_set_t)) {
        errno = EINVAL;
        return -1;
    }
    return 0;
}

/// @brief Query maximum priority value for `policy`.
/// @param policy Scheduling policy (`SCHED_*`).
/// @return Maximum priority integer, or `-1`.
int sched_get_priority_max(int policy)
{
    if (policy == SCHED_OTHER)
        return 0;
    if (policy == SCHED_FIFO || policy == SCHED_RR || policy == SCHED_SPORADIC)
        return 99;
    errno = EINVAL;
    return -1;
}

/// @brief Query minimum priority value for `policy`.
/// @param policy Scheduling policy (`SCHED_*`).
/// @return Minimum priority integer, or `-1`.
int sched_get_priority_min(int policy)
{
    if (policy == SCHED_OTHER)
        return 0;
    if (policy == SCHED_FIFO || policy == SCHED_RR || policy == SCHED_SPORADIC)
        return 1;
    errno = EINVAL;
    return -1;
}

/// @brief Reentrant lookup of user account by login `name`.
/// @param name User login name string.
/// @param pwd Output `passwd` structure.
/// @param buf String storage buffer.
/// @param buflen Byte capacity of `buf`.
/// @param result Output pointer receiving `pwd` or `NULL`.
/// @return Zero on success, or positive `errno`.
int getpwnam_r(const char* name, struct passwd* pwd, char* buf, size_t buflen, struct passwd** result)
{
    if (result != nullptr)
        *result = nullptr;
    if (name == nullptr || pwd == nullptr || buf == nullptr || result == nullptr)
        return EINVAL;
    FILE* f = fopen("/etc/passwd", "r");
    if (f != nullptr) {
        char line[256] { };
        while (fgets(line, sizeof(line), f) != nullptr) {
            if (parsePasswdLine(line, pwd, buf, buflen) && strcmp(pwd->pw_name, name) == 0) {
                fclose(f);
                *result = pwd;
                return 0;
            }
        }
        fclose(f);
    }
    if (strcmp(name, "root") == 0) {
        if (!parsePasswdLine("root:x:0:0:root:/root:/bin/sh", pwd, buf, buflen))
            return ERANGE;
        *result = pwd;
        return 0;
    }
    return 0;
}

/// @brief Reentrant lookup of user account by numeric `uid`.
/// @param uid User identifier.
/// @param pwd Output `passwd` structure.
/// @param buf String storage buffer.
/// @param buflen Byte capacity of `buf`.
/// @param result Output pointer receiving `pwd` or `NULL`.
/// @return Zero on success, or positive `errno`.
int getpwuid_r(uid_t uid, struct passwd* pwd, char* buf, size_t buflen, struct passwd** result)
{
    if (result != nullptr)
        *result = nullptr;
    if (pwd == nullptr || buf == nullptr || result == nullptr)
        return EINVAL;
    FILE* f = fopen("/etc/passwd", "r");
    if (f != nullptr) {
        char line[256] { };
        while (fgets(line, sizeof(line), f) != nullptr) {
            if (parsePasswdLine(line, pwd, buf, buflen) && pwd->pw_uid == uid) {
                fclose(f);
                *result = pwd;
                return 0;
            }
        }
        fclose(f);
    }
    if (uid == 0U) {
        if (!parsePasswdLine("root:x:0:0:root:/root:/bin/sh", pwd, buf, buflen))
            return ERANGE;
        *result = pwd;
        return 0;
    }
    return 0;
}

/// @brief Look up user account by login `name`.
/// @param name User login name string.
/// @return Pointer to static `passwd` record, or `NULL`.
struct passwd* getpwnam(const char* name)
{
    struct passwd* res = nullptr;
    (void)getpwnam_r(name, &g_pwStatic, g_pwBuf, sizeof(g_pwBuf), &res);
    return res;
}

/// @brief Look up user account by numeric `uid`.
/// @param uid User identifier.
/// @return Pointer to static `passwd` record, or `NULL`.
struct passwd* getpwuid(uid_t uid)
{
    struct passwd* res = nullptr;
    (void)getpwuid_r(uid, &g_pwStatic, g_pwBuf, sizeof(g_pwBuf), &res);
    return res;
}

/// @brief Rewind `/etc/passwd` enumeration cursor.
void setpwent(void)
{
    if (g_pwFile != nullptr)
        rewind(g_pwFile);
}

/// @brief Read next entry from `/etc/passwd`.
/// @return Pointer to static `passwd` record, or `NULL` at `EOF`.
struct passwd* getpwent(void)
{
    if (g_pwFile == nullptr)
        g_pwFile = fopen("/etc/passwd", "r");
    if (g_pwFile == nullptr)
        return nullptr;
    char line[256] { };
    while (fgets(line, sizeof(line), g_pwFile) != nullptr) {
        if (parsePasswdLine(line, &g_pwStatic, g_pwBuf, sizeof(g_pwBuf)))
            return &g_pwStatic;
    }
    return nullptr;
}

/// @brief Close `/etc/passwd` enumeration stream.
void endpwent(void)
{
    if (g_pwFile != nullptr) {
        fclose(g_pwFile);
        g_pwFile = nullptr;
    }
}

/// @brief Reentrant lookup of group entry by `name`.
/// @param name Group name string.
/// @param grp Output `group` structure.
/// @param buf String storage buffer.
/// @param buflen Byte capacity of `buf`.
/// @param result Output pointer receiving `grp` or `NULL`.
/// @return Zero on success, or positive `errno`.
int getgrnam_r(const char* name, struct group* grp, char* buf, size_t buflen, struct group** result)
{
    if (result != nullptr)
        *result = nullptr;
    if (name == nullptr || grp == nullptr || buf == nullptr || result == nullptr)
        return EINVAL;
    FILE* f = fopen("/etc/group", "r");
    if (f != nullptr) {
        char line[256] { };
        while (fgets(line, sizeof(line), f) != nullptr) {
            if (parseGroupLine(line, grp, buf, buflen) && strcmp(grp->gr_name, name) == 0) {
                fclose(f);
                *result = grp;
                return 0;
            }
        }
        fclose(f);
    }
    if (strcmp(name, "root") == 0) {
        if (!parseGroupLine("root:x:0:", grp, buf, buflen))
            return ERANGE;
        *result = grp;
        return 0;
    }
    return 0;
}

/// @brief Reentrant lookup of group entry by numeric `gid`.
/// @param gid Group identifier.
/// @param grp Output `group` structure.
/// @param buf String storage buffer.
/// @param buflen Byte capacity of `buf`.
/// @param result Output pointer receiving `grp` or `NULL`.
/// @return Zero on success, or positive `errno`.
int getgrgid_r(gid_t gid, struct group* grp, char* buf, size_t buflen, struct group** result)
{
    if (result != nullptr)
        *result = nullptr;
    if (grp == nullptr || buf == nullptr || result == nullptr)
        return EINVAL;
    FILE* f = fopen("/etc/group", "r");
    if (f != nullptr) {
        char line[256] { };
        while (fgets(line, sizeof(line), f) != nullptr) {
            if (parseGroupLine(line, grp, buf, buflen) && grp->gr_gid == gid) {
                fclose(f);
                *result = grp;
                return 0;
            }
        }
        fclose(f);
    }
    if (gid == 0U) {
        if (!parseGroupLine("root:x:0:", grp, buf, buflen))
            return ERANGE;
        *result = grp;
        return 0;
    }
    return 0;
}

/// @brief Look up group entry by `name`.
/// @param name Group name string.
/// @return Pointer to static `group` record, or `NULL`.
struct group* getgrnam(const char* name)
{
    struct group* res = nullptr;
    (void)getgrnam_r(name, &g_grStatic, g_grBuf, sizeof(g_grBuf), &res);
    return res;
}

/// @brief Look up group entry by numeric `gid`.
/// @param gid Group identifier.
/// @return Pointer to static `group` record, or `NULL`.
struct group* getgrgid(gid_t gid)
{
    struct group* res = nullptr;
    (void)getgrgid_r(gid, &g_grStatic, g_grBuf, sizeof(g_grBuf), &res);
    return res;
}

/// @brief Rewind `/etc/group` enumeration cursor.
void setgrent(void)
{
    if (g_grFile != nullptr)
        rewind(g_grFile);
}

/// @brief Read next entry from `/etc/group`.
/// @return Pointer to static `group` record, or `NULL` at `EOF`.
struct group* getgrent(void)
{
    if (g_grFile == nullptr)
        g_grFile = fopen("/etc/group", "r");
    if (g_grFile == nullptr)
        return nullptr;
    char line[256] { };
    while (fgets(line, sizeof(line), g_grFile) != nullptr) {
        if (parseGroupLine(line, &g_grStatic, g_grBuf, sizeof(g_grBuf)))
            return &g_grStatic;
    }
    return nullptr;
}

/// @brief Close `/etc/group` enumeration stream.
void endgrent(void)
{
    if (g_grFile != nullptr) {
        fclose(g_grFile);
        g_grFile = nullptr;
    }
}

/// @brief Invoke a compatibility system call by numeric identifier.
/// @param number Compatibility syscall number (`SYS_*`).
/// @return System call result, or `-1` with `errno` set.
long syscall(long number, ...)
{
    // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
    va_list args;
    va_start(args, number);
    long result = -1L;
    switch (number) {
    case SYS_read: {
        const int fd       = va_arg(args, int);
        void* const buf    = va_arg(args, void*);
        const size_t count = va_arg(args, size_t);
        result             = static_cast<long>(read(fd, buf, count));
        break;
    }
    default:
        errno  = ENOSYS;
        result = -1L;
        break;
    }
    va_end(args);
    return result;
}

} // extern "C"
