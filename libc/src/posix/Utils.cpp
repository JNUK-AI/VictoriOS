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
char g_syslogIdent[64] {};

/// @brief Compare two C strings for `qsort` inside `glob`. @param a Input. @param b Input. @return Result.
/// @satisfies POSIX-2024-FS-001-07
int cmpGlobPaths(const void* a, const void* b) noexcept
{
    const char* sa = *static_cast<const char* const*>(a);
    const char* sb = *static_cast<const char* const*>(b);
    return strcmp(sa, sb);
}

/// @brief Dynamic string vector helper for `glob`.
/// @satisfies POSIX-2024-FS-001-07
struct GlobVec {
    /// @brief Array of heap-allocated path strings.
    char** items { nullptr };
    /// @brief Active element count.
    size_t count { 0U };
    /// @brief Allocated pointer capacity.
    size_t cap { 0U };
    /// @brief Leading `NULL` slot count (`gl_offs`).
    size_t offs { 0U };

    /// @brief Append one heap-duplicated string `s` to `items`. @param s Input. @return Result.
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

/// @brief Test whether string `s` contains unescaped glob wildcard metacharacters. @param s Input. @param noEscape
/// Input. @return Result.
/// @satisfies POSIX-2024-FS-001-07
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
/// @satisfies POSIX-2024-FS-001-07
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

/// @brief Append a trailing slash to `full` when `GLOB_MARK` is set and the path is a directory. @param full Input.
/// @param cap Input. @param mode Input. @param flags Input.
/// @satisfies POSIX-2024-FS-001-07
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

/// @brief Handle a failed `opendir` during glob traversal. @param openPath Input. @param ctx Input. @return Result.
/// @satisfies POSIX-2024-FS-001-07
int handleGlobOpenErr(const char* openPath, const GlobCtx& ctx) noexcept
{
    if (ctx.errfunc != nullptr && ctx.errfunc(openPath, errno) != 0)
        return GLOB_ABORTED;
    return (ctx.flags & GLOB_ERR) != 0 ? GLOB_ABORTED : 0;
}

/// @brief Test whether glob matching skips a directory entry name. @param name Input. @return Result.
/// @satisfies POSIX-2024-FS-001-07
bool isDotEntry(const char* name) noexcept
{
    return strcmp(name, ".") == 0 || strcmp(name, "..") == 0;
}

/// @brief Match a non-wildcard leaf path against `dirPrefix`. @param dirPrefix Input. @param pattern Input. @param ctx
/// Input. @return Result.
/// @satisfies POSIX-2024-FS-001-07
int globWalkLiteralLeaf(const char* dirPrefix, const char* pattern, const GlobCtx& ctx) noexcept
{
    char full[PATH_MAX] {};
    snprintf(full, sizeof(full), "%s%s", dirPrefix, pattern);
    struct stat st {};
    if (lstat(full, &st) == 0) {
        maybeMarkGlobDir(full, sizeof(full), st.st_mode, ctx.flags);
        if (!ctx.vec->push(full))
            return GLOB_NOSPACE;
    }
    return 0;
}

/// @brief Match a leaf pattern (containing no slash) against `dirPrefix`. @param dirPrefix Input. @param pattern Input.
/// @param ctx Input. @return Result.
/// @satisfies POSIX-2024-FS-001-07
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
        char full[PATH_MAX] {};
        snprintf(full, sizeof(full), "%s%s", dirPrefix, ent->d_name);
        if ((ctx.flags & GLOB_MARK) != 0) {
            struct stat st {};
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

/// @brief Traverse subdirectories matching wildcard segment `seg` and recurse on `rest`. @param dirPrefix Input. @param
/// seg Input. @param rest Input. @param ctx Input. @return Result.
/// @satisfies POSIX-2024-FS-001-07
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
        char nextPrefix[PATH_MAX] {};
        snprintf(nextPrefix, sizeof(nextPrefix), "%s%s/", dirPrefix, ent->d_name);
        struct stat st {};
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

/// @brief Expand `pattern` into `ctx.vec` starting from base directory `dirPrefix`. @param dirPrefix Input. @param
/// pattern Input. @param ctx Input. @return Result.
/// @satisfies POSIX-2024-FS-001-29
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

    char seg[256] {};
    const size_t segLen = static_cast<size_t>(slash - pattern);
    if (segLen >= sizeof(seg))
        return GLOB_NOSPACE;
    memcpy(seg, pattern, segLen);
    seg[segLen]      = '\0';
    const char* rest = slash + 1;
    while (*rest == '/')
        ++rest;

    if (!hasWildcard(seg, ctx.noEscape)) {
        char nextPrefix[PATH_MAX] {};
        snprintf(nextPrefix, sizeof(nextPrefix), "%s%s/", dirPrefix, seg);
        return globWalk(nextPrefix, rest, ctx);
    }
    return globWalkWildcardDir(dirPrefix, seg, rest, ctx);
}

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
/// @satisfies POSIX-2024-FS-001-29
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
/// @satisfies POSIX-2024-FS-001-29
int getopt(int argc, char* const argv[], const char* optstring)
{
    return getopt_long(argc, argv, optstring, nullptr, nullptr);
}

/// @brief Parse short and single-dash long options in `argv`.
/// @satisfies POSIX-2024-FS-001-29
int getopt_long_only(int argc, char* const argv[], const char* optstring, const struct option* longopts, int* longindex)
{
    return getopt_long(argc, argv, optstring, longopts, longindex);
}

/// @brief Match `string` against shell wildcard `pattern`.
/// @satisfies POSIX-2024-FS-001-29
int fnmatch(const char* pattern, const char* string, int flags)
{
    return victorios::libc::fnMatch(pattern, string, flags) == 0 ? 0 : FNM_NOMATCH;
}

/// @brief Seed `vec` from an existing `glob_t` when `GLOB_APPEND` is requested.
/// @satisfies POSIX-2024-FS-001-29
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
/// @satisfies POSIX-2024-FS-001-29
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
/// @satisfies POSIX-2024-FS-001-29
int glob(const char* pattern, int flags, GlobErrFn errfunc, glob_t* pglob)
{
    if (pattern == nullptr || pglob == nullptr)
        return GLOB_ABORTED;
    GlobVec vec {};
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
/// @satisfies POSIX-2024-FS-001-29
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
/// @satisfies POSIX-2024-FS-001-29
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
/// @satisfies POSIX-2024-FS-001-30
int regexec(const regex_t* preg, const char* string, size_t nmatch, regmatch_t pmatch[], int eflags)
{
    if (preg == nullptr || preg->__impl == nullptr || string == nullptr)
        return REG_NOMATCH;
    const auto* prog = static_cast<const victorios::libc::RegexProgram*>(preg->__impl);
    victorios::libc::RegexMatch local[victorios::libc::kMaxRegexGroups] {};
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
/// @satisfies POSIX-2024-FS-001-30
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
/// @satisfies POSIX-2024-FS-001-30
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
/// @satisfies POSIX-2024-FS-001-30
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
/// @satisfies POSIX-2024-FS-001-30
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
/// @satisfies POSIX-2024-FS-001-30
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
/// @satisfies POSIX-2024-FS-001-30
void vsyslog(int priority, const char* format,
    va_list ap) // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
{
    if (!victorios::libc::syslogMaskAllows(g_syslogMask, priority) || format == nullptr)
        return;
    char body[512] {};
    // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
    (void)vsnprintf(body, sizeof(body), format, ap);
    body[sizeof(body) - 1U] = '\0';

    struct timespec ts {};
    (void)clock_gettime(CLOCK_REALTIME, &ts);
    struct tm tmv {};
    (void)gmtime_r(&ts.tv_sec, &tmv);
    char line[victorios::libc::kSyslogLineMax] {};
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
/// @satisfies POSIX-2024-FS-001-30
void syslog(int priority, const char* format, ...)
{
    // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
    va_list ap;
    va_start(ap, format);
    vsyslog(priority, format, ap);
    va_end(ap);
}

/// @brief Close active system logger connection.
/// @satisfies POSIX-2024-FS-001-30
void closelog(void)
{
    g_syslogIdent[0] = '\0';
}

/// @brief Set log priority mask and return previous mask.
/// @satisfies POSIX-2024-FS-001-30
int setlogmask(int mask)
{
    const int prev = g_syslogMask;
    if (mask != 0)
        g_syslogMask = mask;
    return prev;
}

} // extern "C"
