/* Sovereign POSIX.1-2024 shell variables, functions, and built-in commands. */
#include "xcu.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <glob.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

void sh_set_var(const char* name, const char* value, int doExport)
{
    if (name == NULL || name[0] == '\0')
        return;
    for (int i = 0; i < g_sh.varCount; ++i) {
        if (strcmp(g_sh.vars[i].name, name) == 0) {
            if (g_sh.vars[i].readonly)
                return;
            free(g_sh.vars[i].value);
            g_sh.vars[i].value = strdup(value != NULL ? value : "");
            if (doExport)
                g_sh.vars[i].exported = 1;
            if (g_sh.vars[i].exported)
                (void)setenv(name, g_sh.vars[i].value, 1);
            return;
        }
    }
    if (g_sh.varCount < SH_MAX_VARS) {
        ShVar* v    = &g_sh.vars[g_sh.varCount++];
        v->name     = strdup(name);
        v->value    = strdup(value != NULL ? value : "");
        v->exported = doExport;
        v->readonly = 0;
        if (doExport)
            (void)setenv(name, v->value, 1);
    }
}

const char* sh_get_var(const char* name)
{
    for (int i = 0; i < g_sh.varCount; ++i) {
        if (strcmp(g_sh.vars[i].name, name) == 0)
            return g_sh.vars[i].value;
    }
    return getenv(name);
}

void sh_unset_var(const char* name)
{
    for (int i = 0; i < g_sh.varCount; ++i) {
        if (strcmp(g_sh.vars[i].name, name) == 0) {
            if (g_sh.vars[i].readonly)
                return;
            free(g_sh.vars[i].name);
            free(g_sh.vars[i].value);
            g_sh.vars[i] = g_sh.vars[--g_sh.varCount];
            break;
        }
    }
    (void)unsetenv(name);
}

void sh_set_func(const char* name, const char* body)
{
    for (int i = 0; i < g_sh.funcCount; ++i) {
        if (strcmp(g_sh.funcs[i].name, name) == 0) {
            free(g_sh.funcs[i].body);
            g_sh.funcs[i].body = strdup(body);
            return;
        }
    }
    if (g_sh.funcCount < SH_MAX_FUNCS) {
        g_sh.funcs[g_sh.funcCount].name = strdup(name);
        g_sh.funcs[g_sh.funcCount].body = strdup(body);
        ++g_sh.funcCount;
    }
}

const char* sh_get_func(const char* name)
{
    for (int i = 0; i < g_sh.funcCount; ++i) {
        if (strcmp(g_sh.funcs[i].name, name) == 0)
            return g_sh.funcs[i].body;
    }
    return NULL;
}

int sh_hex_val(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F')
        return 10 + (c - 'A');
    return -1;
}

int sh_is_name_start(char c)
{
    return isalpha((unsigned char)c) || c == '_';
}

int sh_is_name_char(char c)
{
    return isalnum((unsigned char)c) || c == '_';
}

/* --- Built-in commands --- */
static int sh_builtin_read(int argc, char** argv)
{
    int delim = '\n';
    int i     = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "-r") == 0) {
            /* Raw mode accepted. */
        } else if (strcmp(argv[i], "-d") == 0 && i + 1 < argc) {
            delim = (unsigned char)argv[++i][0];
        } else if (strncmp(argv[i], "-d", 2U) == 0) {
            delim = (unsigned char)argv[i][2];
        }
        ++i;
    }
    char line[4096];
    size_t len = 0U;
    int gotAny = 0;
    for (;;) {
        unsigned char ch = 0U;
        ssize_t r        = read(STDIN_FILENO, &ch, 1U);
        if (r <= 0)
            break;
        gotAny = 1;
        if ((int)ch == delim)
            break;
        if (len + 1U < sizeof(line))
            line[len++] = (char)ch;
    }
    line[len] = '\0';
    if (i >= argc) {
        sh_set_var("REPLY", line, 0);
        return gotAny ? 0 : 1;
    }
    char* p = line;
    for (; i < argc; ++i) {
        while (*p == ' ' || *p == '\t')
            ++p;
        if (i + 1 == argc) {
            sh_set_var(argv[i], p, 0);
            break;
        }
        char* start = p;
        while (*p != '\0' && *p != ' ' && *p != '\t')
            ++p;
        if (*p != '\0')
            *p++ = '\0';
        sh_set_var(argv[i], start, 0);
    }
    return gotAny ? 0 : 1;
}

static int sh_builtin_set(int argc, char** argv)
{
    if (argc < 2) {
        for (int i = 0; i < g_sh.varCount; ++i)
            printf("%s=%s\n", g_sh.vars[i].name, g_sh.vars[i].value);
        return 0;
    }
    int i = 1;
    while (i < argc) {
        const char* a = argv[i];
        if (strcmp(a, "--") == 0) {
            ++i;
            int oldCount  = g_sh.posCount;
            g_sh.posCount = 0;
            while (i < argc && g_sh.posCount < SH_MAX_POS) {
                free(g_sh.posArgs[g_sh.posCount]);
                g_sh.posArgs[g_sh.posCount++] = strdup(argv[i++]);
            }
            for (int k = g_sh.posCount; k < oldCount; ++k) {
                free(g_sh.posArgs[k]);
                g_sh.posArgs[k] = NULL;
            }
            return 0;
        }
        if ((a[0] == '-' || a[0] == '+') && a[1] != '\0') {
            int on = (a[0] == '-');
            if (strcmp(a + 1, "o") == 0 && i + 1 < argc) {
                const char* opt = argv[++i];
                if (strcmp(opt, "pipefail") == 0)
                    g_sh.optPipefail = on;
                else if (strcmp(opt, "errexit") == 0)
                    g_sh.optErrexit = on;
                else if (strcmp(opt, "nounset") == 0)
                    g_sh.optNounset = on;
                else if (strcmp(opt, "xtrace") == 0)
                    g_sh.optXtrace = on;
                else if (strcmp(opt, "noglob") == 0)
                    g_sh.optNoglob = on;
                ++i;
                continue;
            }
            for (const char* p = a + 1; *p != '\0'; ++p) {
                if (*p == 'e')
                    g_sh.optErrexit = on;
                else if (*p == 'u')
                    g_sh.optNounset = on;
                else if (*p == 'x')
                    g_sh.optXtrace = on;
                else if (*p == 'f')
                    g_sh.optNoglob = on;
            }
            ++i;
            continue;
        }
        break;
    }
    return 0;
}

/// @brief Check whether `name` is a shell-only builtin handled by `sh_run_builtin`.
/// @param name Command name to test.
/// @return Non-zero when `name` matches a shell-only builtin.
static int sh_is_pure_builtin(const char* name)
{
    static const char* const kBuiltins[] = { ":", ".", "alias", "break", "cd", "command", "continue", "eval", "exec",
        "exit", "export", "hash", "local", "read", "readonly", "return", "set", "shift", "times", "trap", "type",
        "ulimit", "umask", "unalias", "unset", "wait" };
    for (size_t i = 0U; i < (sizeof(kBuiltins) / sizeof(kBuiltins[0])); ++i) {
        if (strcmp(name, kBuiltins[i]) == 0)
            return 1;
    }
    return 0;
}

/// @brief Format `<dir>/<name>` safely into `out` and verify regular executable access.
/// @param dir Directory prefix (never null).
/// @param dirLen Byte length of `dir`.
/// @param name Command filename without slashes.
/// @param out Destination path buffer.
/// @param cap Byte capacity of `out`.
/// @return Non-zero when `out` names a runnable regular file or `/bin` `XCU` applet.
static int sh_probe_candidate(const char* dir, size_t dirLen, const char* name, char* out, size_t cap)
{
    if (dirLen >= cap)
        return 0;
    const int n = snprintf(out, cap, "%.*s/%s", (int)dirLen, dir, name);
    if (n <= 0 || (size_t)n >= cap)
        return 0;
    if (dirLen == 4U && memcmp(dir, "/bin", 4U) == 0 && xcu_lookup(name) != NULL)
        return 1;
    struct stat st;
    return stat(out, &st) == 0 && !S_ISDIR(st.st_mode) && (st.st_mode & 0111) != 0 && access(out, X_OK) == 0;
}

/// @brief Resolve `name` directly or by searching colon-separated `PATH` entries.
/// @param name Command name or path to locate.
/// @param out Destination buffer receiving the resolved path.
/// @param cap Byte capacity of `out`.
/// @return Non-zero when an executable target was written to `out`.
static int sh_find_in_path(const char* name, char* out, size_t cap)
{
    if (name == NULL || name[0] == '\0' || out == NULL || cap == 0U)
        return 0;
    if (strchr(name, '/') != NULL) {
        struct stat st;
        const int n = snprintf(out, cap, "%s", name);
        return (n > 0) && ((size_t)n < cap) && (stat(out, &st) == 0) && !S_ISDIR(st.st_mode)
            && ((st.st_mode & 0111) != 0) && (access(out, X_OK) == 0);
    }
    const char* pathEnv = sh_get_var("PATH");
    if (pathEnv == NULL || pathEnv[0] == '\0')
        pathEnv = "/bin:/usr/bin:/usr/local/bin";
    const char* cur = pathEnv;
    for (;;) {
        const char* colon = strchr(cur, ':');
        size_t segLen     = colon != NULL ? (size_t)(colon - cur) : strlen(cur);
        const char* seg   = (segLen == 0U) ? "." : cur;
        size_t effLen     = (segLen == 0U) ? 1U : segLen;
        if (sh_probe_candidate(seg, effLen, name, out, cap))
            return 1;
        if (colon == NULL)
            break;
        cur = colon + 1;
    }
    return 0;
}

/// @brief Implement the POSIX `type` builtin with function, builtin, and `PATH` precedence.
/// @param name Command name to describe.
/// @return Zero when found, or `1` when missing.
static int sh_builtin_type(const char* name)
{
    if (sh_get_func(name) != NULL) {
        printf("%s is a shell function\n", name);
        return 0;
    }
    if (sh_is_pure_builtin(name)) {
        printf("%s is a shell builtin\n", name);
        return 0;
    }
    char found[PATH_MAX];
    if (sh_find_in_path(name, found, sizeof(found))) {
        printf("%s is %s\n", name, found);
        return 0;
    }
    fprintf(stderr, "%s: not found\n", name);
    return 1;
}

/// @brief Implement `command -v` with function, builtin, and `PATH` precedence.
/// @param name Command name to resolve.
/// @return Zero when found, or `1` when missing.
static int sh_builtin_command_v(const char* name)
{
    if (sh_get_func(name) != NULL || sh_is_pure_builtin(name)) {
        printf("%s\n", name);
        return 0;
    }
    char found[PATH_MAX];
    if (sh_find_in_path(name, found, sizeof(found))) {
        printf("%s\n", found);
        return 0;
    }
    return 1;
}

int sh_run_builtin(int argc, char** argv, int* handled)
{
    const char* cmd = argv[0];
    *handled        = 1;
    if (strcmp(cmd, ":") == 0 || strcmp(cmd, "true") == 0)
        return 0;
    if (strcmp(cmd, "false") == 0)
        return 1;
    if (strcmp(cmd, "cd") == 0) {
        const char* dir = (argc > 1) ? argv[1] : sh_get_var("HOME");
        if (dir == NULL)
            dir = "/";
        if (chdir(dir) != 0) {
            fprintf(stderr, "cd: %s: %s\n", dir, strerror(errno));
            return 1;
        }
        char cwd[PATH_MAX];
        if (getcwd(cwd, sizeof(cwd)) != NULL)
            sh_set_var("PWD", cwd, 1);
        return 0;
    }
    if (strcmp(cmd, "exit") == 0) {
        g_sh.exitRequested = 1;
        g_sh.exitCode      = (argc > 1) ? (int)strtol(argv[1], NULL, 10) : g_sh.lastStatus;
        return g_sh.exitCode;
    }
    if (strcmp(cmd, "return") == 0) {
        g_sh.returnRequested = 1;
        g_sh.returnCode      = (argc > 1) ? (int)strtol(argv[1], NULL, 10) : g_sh.lastStatus;
        return g_sh.returnCode;
    }
    if (strcmp(cmd, "break") == 0) {
        g_sh.breakCount = (argc > 1) ? (int)strtol(argv[1], NULL, 10) : 1;
        return 0;
    }
    if (strcmp(cmd, "continue") == 0) {
        g_sh.continueCount = (argc > 1) ? (int)strtol(argv[1], NULL, 10) : 1;
        return 0;
    }
    if (strcmp(cmd, "export") == 0) {
        for (int i = 1; i < argc; ++i) {
            char* eq = strchr(argv[i], '=');
            if (eq != NULL) {
                *eq = '\0';
                sh_set_var(argv[i], eq + 1, 1);
                *eq = '=';
            } else {
                const char* val = sh_get_var(argv[i]);
                sh_set_var(argv[i], val != NULL ? val : "", 1);
            }
        }
        return 0;
    }
    if (strcmp(cmd, "readonly") == 0) {
        int rc = 0;
        for (int i = 1; i < argc; ++i) {
            char* eq        = strchr(argv[i], '=');
            const char* key = argv[i];
            if (eq != NULL) {
                *eq = '\0';
            }
            int found = -1;
            for (int v = 0; v < g_sh.varCount; ++v) {
                if (strcmp(g_sh.vars[v].name, key) == 0) {
                    found = v;
                    break;
                }
            }
            if (eq != NULL) {
                if (found >= 0 && g_sh.vars[found].readonly) {
                    fprintf(stderr, "sh: %s: readonly variable\n", key);
                    rc = 1;
                } else {
                    sh_set_var(key, eq + 1, 0);
                    for (int v = 0; v < g_sh.varCount; ++v) {
                        if (strcmp(g_sh.vars[v].name, key) == 0) {
                            g_sh.vars[v].readonly = 1;
                            break;
                        }
                    }
                }
                *eq = '=';
            } else {
                if (found < 0) {
                    const char* envVal = getenv(key);
                    sh_set_var(key, envVal != NULL ? envVal : "", 0);
                }
                for (int v = 0; v < g_sh.varCount; ++v) {
                    if (strcmp(g_sh.vars[v].name, key) == 0) {
                        g_sh.vars[v].readonly = 1;
                        break;
                    }
                }
            }
        }
        return rc;
    }
    if (strcmp(cmd, "unset") == 0) {
        for (int i = 1; i < argc; ++i)
            sh_unset_var(argv[i]);
        return 0;
    }
    if (strcmp(cmd, "shift") == 0) {
        int n = (argc > 1) ? (int)strtol(argv[1], NULL, 10) : 1;
        if (n < 0 || n > g_sh.posCount)
            return 1;
        for (int i = 0; i < n; ++i) {
            free(g_sh.posArgs[i]);
            g_sh.posArgs[i] = NULL;
        }
        for (int i = n; i < g_sh.posCount; ++i)
            g_sh.posArgs[i - n] = g_sh.posArgs[i];
        for (int i = g_sh.posCount - n; i < g_sh.posCount; ++i)
            g_sh.posArgs[i] = NULL;
        g_sh.posCount -= n;
        return 0;
    }
    if (strcmp(cmd, "set") == 0)
        return sh_builtin_set(argc, argv);
    if (strcmp(cmd, "read") == 0)
        return sh_builtin_read(argc, argv);
    if (strcmp(cmd, "eval") == 0) {
        char buf[SH_BUF_SIZE];
        size_t pos = 0U;
        buf[0]     = '\0';
        for (int i = 1; i < argc; ++i) {
            if (i > 1)
                sh_append(buf, &pos, sizeof(buf), " ");
            sh_append(buf, &pos, sizeof(buf), argv[i]);
        }
        return sh_eval_script(buf);
    }
    if (strcmp(cmd, ".") == 0 && argc > 1) {
        FILE* f = fopen(argv[1], "r");
        if (f == NULL)
            return 1;
        char buf[SH_BUF_SIZE];
        size_t n = fread(buf, 1U, sizeof(buf) - 1U, f);
        buf[n]   = '\0';
        (void)fclose(f);
        return sh_eval_script(buf);
    }
    if (strcmp(cmd, "trap") == 0) {
        if (argc >= 3 && strcmp(argv[2], "EXIT") == 0) {
            free(g_sh.trapExit);
            g_sh.trapExit = strdup(argv[1]);
        }
        return 0;
    }
    if (strcmp(cmd, "umask") == 0) {
        if (argc < 2) {
            mode_t m = umask(0);
            (void)umask(m);
            printf("%04o\n", (unsigned)m);
        } else {
            (void)umask((mode_t)strtoul(argv[1], NULL, 8));
        }
        return 0;
    }
    if (strcmp(cmd, "wait") == 0) {
        int st = 0;
        while (wait(&st) > 0)
            ;
        return 0;
    }
    if (strcmp(cmd, "exec") == 0 && argc > 1) {
        execvp(argv[1], argv + 1);
        fprintf(stderr, "exec: %s: %s\n", argv[1], strerror(errno));
        return errno == ENOENT ? 127 : 126;
    }
    if (strcmp(cmd, "type") == 0 && argc > 1)
        return sh_builtin_type(argv[1]);
    if (strcmp(cmd, "command") == 0 && argc > 1) {
        if (strcmp(argv[1], "-v") == 0 && argc > 2)
            return sh_builtin_command_v(argv[2]);
        return sh_run_builtin(argc - 1, argv + 1, handled);
    }
    if (strcmp(cmd, "echo") == 0)
        return xcu_echo(argc, argv);
    if (strcmp(cmd, "printf") == 0)
        return xcu_printf(argc, argv);
    if (strcmp(cmd, "pwd") == 0)
        return xcu_pwd(argc, argv);
    if (strcmp(cmd, "test") == 0 || strcmp(cmd, "[") == 0)
        return xcu_test(argc, argv);
    if (strcmp(cmd, "kill") == 0)
        return xcu_kill(argc, argv);
    if (strcmp(cmd, "local") == 0) {
        for (int i = 1; i < argc; ++i) {
            char* eq = strchr(argv[i], '=');
            if (eq != NULL) {
                *eq = '\0';
                sh_set_var(argv[i], eq + 1, 0);
                *eq = '=';
            }
        }
        return 0;
    }
    if (strcmp(cmd, "alias") == 0 || strcmp(cmd, "unalias") == 0 || strcmp(cmd, "hash") == 0
        || strcmp(cmd, "ulimit") == 0 || strcmp(cmd, "times") == 0) {
        return 0;
    }
    *handled = 0;
    return 0;
}
