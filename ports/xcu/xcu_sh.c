/* Sovereign POSIX.1-2024 (Issue 8) command interpreter shell. */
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

ShState g_sh;

static void sh_restore_redirs(ShRedir* redirs, int nRedirs, int saved[SH_MAX_REDIRS])
{
    for (int i = nRedirs - 1; i >= 0; --i) {
        if (saved[i] >= 0) {
            (void)dup2(saved[i], redirs[i].fd);
            (void)close(saved[i]);
        }
    }
}

static int sh_apply_redirs(ShRedir* redirs, int nRedirs, int saved[SH_MAX_REDIRS])
{
    for (int k = 0; k < SH_MAX_REDIRS; ++k)
        saved[k] = -1;
    for (int i = 0; i < nRedirs; ++i) {
        saved[i] = dup(redirs[i].fd);
        if (redirs[i].mode == 3) {
            if (redirs[i].targetFd < 0)
                (void)close(redirs[i].fd);
            else
                (void)dup2(redirs[i].targetFd, redirs[i].fd);
            continue;
        }
        int flags
            = (redirs[i].mode == 0) ? O_RDONLY : (O_WRONLY | O_CREAT | (redirs[i].mode == 2 ? O_APPEND : O_TRUNC));
        int fd = open(redirs[i].target, flags, 0666);
        if (fd < 0) {
            fprintf(stderr, "sh: %s: %s\n", redirs[i].target, strerror(errno));
            sh_restore_redirs(redirs, i + 1, saved);
            for (int k = 0; k < SH_MAX_REDIRS; ++k)
                saved[k] = -1;
            return -1;
        }
        if (fd != redirs[i].fd) {
            if (dup2(fd, redirs[i].fd) < 0) {
                (void)close(fd);
                sh_restore_redirs(redirs, i + 1, saved);
                for (int k = 0; k < SH_MAX_REDIRS; ++k)
                    saved[k] = -1;
                return -1;
            }
            (void)close(fd);
        }
    }
    return 0;
}

static int sh_parse_simple(
    const char* cmd, char* argv[], int* argcOut, ShRedir redirs[], int* nRedirsOut, int* isAssignOnly)
{
    int argc      = 0;
    int nRedirs   = 0;
    const char* p = cmd;
    while (*p != '\0') {
        while (*p == ' ' || *p == '\t')
            ++p;
        if (*p == '\0' || *p == '#')
            break;

        int fd         = -1;
        const char* op = p;
        if (isdigit((unsigned char)*p) && (p[1] == '<' || p[1] == '>')) {
            fd = *p - '0';
            op = p + 1;
        }
        if (*op == '<' || *op == '>') {
            ShRedir r;
            memset(&r, 0, sizeof(r));
            r.fd = (fd >= 0) ? fd : (*op == '<' ? STDIN_FILENO : STDOUT_FILENO);
            if (op[0] == '>' && op[1] == '>') {
                r.mode = 2;
                p      = op + 2;
            } else if (op[0] == '>' && op[1] == '&') {
                r.mode     = 3;
                p          = op + 2;
                r.targetFd = (*p == '-') ? -1 : (int)strtol(p, (char**)&p, 10);
                if (nRedirs < SH_MAX_REDIRS)
                    redirs[nRedirs++] = r;
                continue;
            } else if (op[0] == '<' && op[1] == '&') {
                r.mode     = 3;
                p          = op + 2;
                r.targetFd = (*p == '-') ? -1 : (int)strtol(p, (char**)&p, 10);
                if (nRedirs < SH_MAX_REDIRS)
                    redirs[nRedirs++] = r;
                continue;
            } else {
                r.mode = (*op == '<') ? 0 : 1;
                p      = op + 1;
            }
            while (*p == ' ' || *p == '\t')
                ++p;
            char raw[PATH_MAX];
            size_t rl = 0U;
            while (*p != '\0' && *p != ' ' && *p != '\t' && *p != '<' && *p != '>' && rl + 1U < sizeof(raw))
                raw[rl++] = *p++;
            raw[rl]   = '\0';
            int dummy = 0;
            (void)sh_expand_word(raw, r.target, sizeof(r.target), &dummy);
            if (nRedirs < SH_MAX_REDIRS)
                redirs[nRedirs++] = r;
            continue;
        }

        char raw[2048];
        size_t rl     = 0U;
        uint8_t quote = 0U;
        while (*p != '\0' && rl + 1U < sizeof(raw)) {
            if (quote == 0U) {
                if (*p == ' ' || *p == '\t' || *p == '<' || *p == '>')
                    break;
                if (*p == '\\' && p[1] != '\0') {
                    raw[rl++] = *p++;
                    if (rl + 1U < sizeof(raw))
                        raw[rl++] = *p++;
                    continue;
                }
                if (*p == '\'')
                    quote = 1U;
                else if (*p == '"')
                    quote = 2U;
                else if (*p == '$' && p[1] == '\'') {
                    quote     = 3U;
                    raw[rl++] = *p++;
                }
            } else if (quote == 1U) {
                if (*p == '\'')
                    quote = 0U;
            } else if (quote == 2U) {
                if (*p == '\\' && p[1] != '\0') {
                    raw[rl++] = *p++;
                    if (rl + 1U < sizeof(raw))
                        raw[rl++] = *p++;
                    continue;
                }
                if (*p == '"')
                    quote = 0U;
            } else {
                if (*p == '\\' && p[1] != '\0') {
                    raw[rl++] = *p++;
                    if (rl + 1U < sizeof(raw))
                        raw[rl++] = *p++;
                    continue;
                }
                if (*p == '\'')
                    quote = 0U;
            }
            raw[rl++] = *p++;
        }
        raw[rl] = '\0';

        char exp[2048];
        int hasGlob = 0;
        (void)sh_expand_word(raw, exp, sizeof(exp), &hasGlob);
        if (hasGlob && !g_sh.optNoglob) {
            glob_t gl;
            memset(&gl, 0, sizeof(gl));
            if (glob(exp, 0, NULL, &gl) == 0 && gl.gl_pathc > 0U) {
                for (size_t g = 0U; g < gl.gl_pathc && argc < SH_MAX_ARGS - 1; ++g)
                    argv[argc++] = strdup(gl.gl_pathv[g]);
                globfree(&gl);
                continue;
            }
            globfree(&gl);
        }
        if (argc < SH_MAX_ARGS - 1)
            argv[argc++] = strdup(exp);
    }
    argv[argc]  = NULL;
    *argcOut    = argc;
    *nRedirsOut = nRedirs;

    int allAssign = (argc > 0);
    for (int i = 0; i < argc; ++i) {
        char* eq = strchr(argv[i], '=');
        if (eq == NULL || !sh_is_name_start(argv[i][0])) {
            allAssign = 0;
            break;
        }
    }
    *isAssignOnly = allAssign;
    return 0;
}

static int sh_exec_simple(const char* cmd, int inSubshell)
{
    while (*cmd == ' ' || *cmd == '\t')
        ++cmd;
    size_t cmdLen = strlen(cmd);
    while (cmdLen > 0U && (cmd[cmdLen - 1U] == ' ' || cmd[cmdLen - 1U] == '\t'))
        --cmdLen;
    if (cmdLen >= 2U && cmd[0] == '{' && (cmd[1] == ' ' || cmd[1] == '\t') && cmd[cmdLen - 1U] == '}') {
        char inner[SH_BUF_SIZE];
        size_t innerLen = cmdLen - 2U;
        if (innerLen >= sizeof(inner))
            innerLen = sizeof(inner) - 1U;
        memcpy(inner, cmd + 1U, innerLen);
        inner[innerLen] = '\0';
        return sh_eval_script(inner);
    }

    char* argv[SH_MAX_ARGS];
    ShRedir redirs[SH_MAX_REDIRS];
    int argc = 0, nRedirs = 0, assignOnly = 0;
    (void)sh_parse_simple(cmd, argv, &argc, redirs, &nRedirs, &assignOnly);
    if (argc == 0) {
        int saved[SH_MAX_REDIRS];
        if (nRedirs > 0) {
            (void)sh_apply_redirs(redirs, nRedirs, saved);
            sh_restore_redirs(redirs, nRedirs, saved);
        }
        return 0;
    }
    if (assignOnly) {
        for (int i = 0; i < argc; ++i) {
            char* eq = strchr(argv[i], '=');
            *eq      = '\0';
            sh_set_var(argv[i], eq + 1, 0);
            free(argv[i]);
        }
        return 0;
    }

    int cmdStart = 0;
    while (cmdStart < argc) {
        char* eq = strchr(argv[cmdStart], '=');
        if (eq == NULL || !sh_is_name_start(argv[cmdStart][0]))
            break;
        *eq = '\0';
        sh_set_var(argv[cmdStart], eq + 1, 0);
        *eq = '=';
        ++cmdStart;
    }
    if (cmdStart > 0) {
        for (int i = 0; i < cmdStart; ++i)
            free(argv[i]);
        argc -= cmdStart;
        memmove(argv, argv + cmdStart, (size_t)(argc + 1) * sizeof(char*));
    }

    int rc = 0;
    int saved[SH_MAX_REDIRS];
    for (int i = 0; i < nRedirs; ++i)
        saved[i] = -1;

    const char* fnBody = sh_get_func(argv[0]);
    if (fnBody != NULL) {
        if (nRedirs > 0 && sh_apply_redirs(redirs, nRedirs, saved) != 0)
            rc = 1;
        else
            rc = sh_eval_script(fnBody);
        sh_restore_redirs(redirs, nRedirs, saved);
        for (int i = 0; i < argc; ++i)
            free(argv[i]);
        return rc;
    }

    int handled = 0;
    if (nRedirs > 0 && strcmp(argv[0], "exec") != 0) {
        if (sh_apply_redirs(redirs, nRedirs, saved) != 0) {
            for (int i = 0; i < argc; ++i)
                free(argv[i]);
            return 1;
        }
    }
    rc = sh_run_builtin(argc, argv, &handled);
    if (handled) {
        if (nRedirs > 0 && strcmp(argv[0], "exec") != 0)
            sh_restore_redirs(redirs, nRedirs, saved);
        for (int i = 0; i < argc; ++i)
            free(argv[i]);
        return rc;
    }
    if (nRedirs > 0 && strcmp(argv[0], "exec") != 0)
        sh_restore_redirs(redirs, nRedirs, saved);

    const char* pathEnv = sh_get_var("PATH");
    const int binFirst  = (pathEnv == NULL) || (pathEnv[0] == '\0') || (strcmp(pathEnv, "/bin") == 0)
        || (strncmp(pathEnv, "/bin:", 5U) == 0);
    XcuMainFn appletFn = binFirst ? xcu_lookup(argv[0]) : NULL;
    if (inSubshell) {
        if (nRedirs > 0 && sh_apply_redirs(redirs, nRedirs, saved) != 0)
            _exit(1);
        if (appletFn != NULL) {
            optind  = 1;
            int arc = appletFn(argc, argv);
            (void)fflush(stdout);
            (void)fflush(stderr);
            _exit(arc);
        }
        execvp(argv[0], argv);
        fprintf(stderr, "sh: %s: not found\n", argv[0]);
        _exit(errno == ENOENT ? 127 : 126);
    }

    pid_t pid = fork();
    if (pid < 0) {
        rc = 126;
    } else if (pid == 0) {
        if (nRedirs > 0 && sh_apply_redirs(redirs, nRedirs, saved) != 0)
            _exit(1);
        if (appletFn != NULL) {
            optind  = 1;
            int arc = appletFn(argc, argv);
            (void)fflush(stdout);
            (void)fflush(stderr);
            _exit(arc);
        }
        execvp(argv[0], argv);
        fprintf(stderr, "sh: %s: not found\n", argv[0]);
        _exit(errno == ENOENT ? 127 : 126);
    } else {
        int st   = 0;
        pid_t wr = -1;
        do {
            wr = waitpid(pid, &st, 0);
        } while (wr < 0 && (errno == EINTR || errno == EAGAIN));
        if (wr < 0)
            rc = 1;
        else if (WIFEXITED(st))
            rc = WEXITSTATUS(st);
        else if (WIFSIGNALED(st))
            rc = 128 + WTERMSIG(st);
        else
            rc = 1;
    }
    for (int i = 0; i < argc; ++i)
        free(argv[i]);
    return rc;
}

static int sh_split_top(const char* s, const char* sep, char* parts[], int maxParts, int singlePipe)
{
    int count         = 0;
    size_t slen       = strlen(sep);
    const char* start = s;
    const char* p     = s;
    uint8_t quote     = 0U;
    int paren         = 0;
    while (*p != '\0' && count < maxParts - 1) {
        if (quote == 0U) {
            if (*p == '\\' && p[1] != '\0') {
                p += 2;
                continue;
            }
            if (*p == '\'')
                quote = 1U;
            else if (*p == '"')
                quote = 2U;
            else if (*p == '(')
                ++paren;
            else if (*p == ')' && paren > 0)
                --paren;
            else if (paren == 0 && strncmp(p, sep, slen) == 0) {
                if (singlePipe && p[1] == '|') {
                    p += 2;
                    continue;
                }
                if (strcmp(sep, "|") == 0 && p > s && p[-1] == '>') {
                    ++p;
                    continue;
                }
                size_t len   = (size_t)(p - start);
                parts[count] = (char*)malloc(len + 1U);
                memcpy(parts[count], start, len);
                parts[count][len] = '\0';
                ++count;
                p += slen;
                start = p;
                continue;
            }
        } else if (quote == 1U) {
            if (*p == '\'')
                quote = 0U;
        } else if (quote == 2U) {
            if (*p == '\\' && p[1] != '\0') {
                p += 2;
                continue;
            }
            if (*p == '"')
                quote = 0U;
        }
        ++p;
    }
    parts[count++] = strdup(start);
    return count;
}

static int sh_exec_pipeline(const char* line)
{
    while (*line == ' ' || *line == '\t')
        ++line;
    int negate = 0;
    if (*line == '!' && (line[1] == ' ' || line[1] == '\t')) {
        negate = 1;
        line += 2;
    }
    char* stages[16];
    int n  = sh_split_top(line, "|", stages, 16, 1);
    int rc = 0;
    if (n == 1) {
        rc = sh_exec_simple(stages[0], 0);
        free(stages[0]);
    } else {
        pid_t pids[16];
        int prevRead = -1;
        for (int i = 0; i < n; ++i) {
            int pfd[2] = { -1, -1 };
            if (i + 1 < n && pipe(pfd) != 0)
                return 1;
            pid_t pid = fork();
            if (pid == 0) {
                if (prevRead >= 0) {
                    (void)dup2(prevRead, STDIN_FILENO);
                    (void)close(prevRead);
                }
                if (pfd[1] >= 0) {
                    (void)dup2(pfd[1], STDOUT_FILENO);
                    (void)close(pfd[1]);
                }
                if (pfd[0] >= 0)
                    (void)close(pfd[0]);
                int src = sh_exec_simple(stages[i], 1);
                (void)fflush(stdout);
                (void)fflush(stderr);
                _exit(src);
            }
            pids[i] = pid;
            if (prevRead >= 0)
                (void)close(prevRead);
            if (pfd[1] >= 0)
                (void)close(pfd[1]);
            prevRead = pfd[0];
        }
        int lastRc    = 0;
        int firstFail = 0;
        for (int i = 0; i < n; ++i) {
            int st   = 0;
            pid_t wr = -1;
            do {
                wr = waitpid(pids[i], &st, 0);
            } while (wr < 0 && (errno == EINTR || errno == EAGAIN));
            int code = (wr < 0) ? 1 : (WIFEXITED(st) ? WEXITSTATUS(st) : 128);
            if (i == n - 1)
                lastRc = code;
            if (code != 0 && firstFail == 0)
                firstFail = code;
            free(stages[i]);
        }
        rc = (g_sh.optPipefail && firstFail != 0) ? firstFail : lastRc;
    }
    return negate ? !rc : rc;
}

static int sh_exec_andor(const char* line)
{
    const char* p = line;
    int rc        = 0;
    int runNext   = 1;
    while (*p != '\0') {
        while (*p == ' ' || *p == '\t')
            ++p;
        if (*p == '\0')
            break;
        const char* start = p;
        uint8_t quote     = 0U;
        int paren         = 0;
        int brace         = 0;
        int opType        = 0; /* 0=end, 1=&&, 2=|| */
        while (*p != '\0') {
            if (quote == 0U) {
                if (*p == '\\' && p[1] != '\0') {
                    p += 2;
                    continue;
                }
                if (*p == '\'')
                    quote = 1U;
                else if (*p == '"')
                    quote = 2U;
                else if (*p == '(')
                    ++paren;
                else if (*p == ')' && paren > 0)
                    --paren;
                else if (*p == '{' && (p == start || p[-1] == ' ' || p[-1] == '\t')
                    && (p[1] == ' ' || p[1] == '\t' || p[1] == '\n'))
                    ++brace;
                else if (*p == '}' && brace > 0)
                    --brace;
                else if (paren == 0 && brace == 0 && p[0] == '&' && p[1] == '&') {
                    opType = 1;
                    break;
                } else if (paren == 0 && brace == 0 && p[0] == '|' && p[1] == '|') {
                    opType = 2;
                    break;
                }
            } else if (quote == 1U) {
                if (*p == '\'')
                    quote = 0U;
            } else if (quote == 2U) {
                if (*p == '\\' && p[1] != '\0') {
                    p += 2;
                    continue;
                }
                if (*p == '"')
                    quote = 0U;
            }
            ++p;
        }
        size_t len = (size_t)(p - start);
        if (runNext && len > 0U) {
            char seg[SH_BUF_SIZE];
            if (len >= sizeof(seg))
                len = sizeof(seg) - 1U;
            memcpy(seg, start, len);
            seg[len]        = '\0';
            rc              = sh_exec_pipeline(seg);
            g_sh.lastStatus = rc;
        }
        if (opType == 1) {
            p += 2;
            runNext = (rc == 0);
        } else if (opType == 2) {
            p += 2;
            runNext = (rc != 0);
        } else {
            break;
        }
    }
    return rc;
}

int sh_eval_script(const char* script)
{
    if (script == NULL)
        return 0;
    const char* p = script;
    int rc        = g_sh.lastStatus;
    while (*p != '\0' && !g_sh.exitRequested && !g_sh.returnRequested) {
        while (*p == ' ' || *p == '\t' || *p == '\n' || *p == ';')
            ++p;
        if (*p == '\0')
            break;
        if (*p == '#') {
            while (*p != '\0' && *p != '\n')
                ++p;
            continue;
        }
        /* Handle simple function definition: name() { ... } */
        const char* paren = strstr(p, "()");
        const char* nl    = strchr(p, '\n');
        if (paren != NULL && (nl == NULL || paren < nl) && sh_is_name_start(*p)) {
            size_t nlen = (size_t)(paren - p);
            int valid   = (nlen > 0U && nlen < 64U);
            for (size_t k = 0U; k < nlen && valid; ++k) {
                if (!sh_is_name_char(p[k]))
                    valid = 0;
            }
            if (valid) {
                const char* ob = strchr(paren + 2, '{');
                const char* cb = ob != NULL ? strchr(ob + 1, '}') : NULL;
                if (ob != NULL && cb != NULL) {
                    char fname[64];
                    memcpy(fname, p, nlen);
                    fname[nlen] = '\0';
                    size_t blen = (size_t)(cb - (ob + 1));
                    char* body  = (char*)malloc(blen + 1U);
                    memcpy(body, ob + 1, blen);
                    body[blen] = '\0';
                    sh_set_func(fname, body);
                    free(body);
                    p = cb + 1;
                    continue;
                }
            }
        }
        /* Extract single command list up to unquoted newline or ';' */
        const char* start = p;
        uint8_t quote     = 0U;
        int braceDepth    = 0;
        while (*p != '\0') {
            if (quote == 0U) {
                if (*p == '\\' && p[1] != '\0') {
                    p += 2;
                    continue;
                }
                if (*p == '\'')
                    quote = 1U;
                else if (*p == '"')
                    quote = 2U;
                else if (*p == '{' && (p == start || p[-1] == ' ' || p[-1] == '\t')
                    && (p[1] == ' ' || p[1] == '\t' || p[1] == '\n'))
                    ++braceDepth;
                else if (*p == '}' && braceDepth > 0)
                    --braceDepth;
                else if (braceDepth == 0 && (*p == ';' || *p == '\n'))
                    break;
            } else if (quote == 1U) {
                if (*p == '\'')
                    quote = 0U;
            } else if (quote == 2U) {
                if (*p == '\\' && p[1] != '\0') {
                    p += 2;
                    continue;
                }
                if (*p == '"')
                    quote = 0U;
            }
            ++p;
        }
        size_t len = (size_t)(p - start);
        if (len > 0U) {
            char stmt[SH_BUF_SIZE];
            if (len >= sizeof(stmt))
                len = sizeof(stmt) - 1U;
            memcpy(stmt, start, len);
            stmt[len]       = '\0';
            rc              = sh_exec_andor(stmt);
            g_sh.lastStatus = rc;
            if (g_sh.optErrexit && rc != 0)
                break;
        }
        if (*p == ';' || *p == '\n')
            ++p;
    }
    return rc;
}

int xcu_sh(int argc, char** argv)
{
    memset(&g_sh, 0, sizeof(g_sh));
    g_sh.arg0 = (argc > 0 && argv[0] != NULL) ? argv[0] : "sh";

    const char* cmdStr = NULL;
    int i              = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (strcmp(argv[i], "-c") == 0 && i + 1 < argc) {
            cmdStr = argv[++i];
            ++i;
            break;
        }
        if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            if (strcmp(argv[++i], "pipefail") == 0)
                g_sh.optPipefail = 1;
            ++i;
            continue;
        }
        for (const char* p = argv[i] + 1; *p != '\0'; ++p) {
            if (*p == 'i')
                g_sh.interactive = 1;
            else if (*p == 'e')
                g_sh.optErrexit = 1;
            else if (*p == 'u')
                g_sh.optNounset = 1;
            else if (*p == 'x')
                g_sh.optXtrace = 1;
            else if (*p == 'f')
                g_sh.optNoglob = 1;
        }
        ++i;
    }

    if (cmdStr != NULL) {
        if (i < argc)
            g_sh.arg0 = argv[i++];
        while (i < argc && g_sh.posCount < SH_MAX_POS)
            g_sh.posArgs[g_sh.posCount++] = strdup(argv[i++]);
        int rc = sh_eval_script(cmdStr);
        if (g_sh.trapExit != NULL)
            (void)sh_eval_script(g_sh.trapExit);
        return g_sh.exitRequested ? g_sh.exitCode : rc;
    }

    if (i < argc) {
        const char* scriptPath = argv[i++];
        g_sh.arg0              = (char*)scriptPath;
        while (i < argc && g_sh.posCount < SH_MAX_POS)
            g_sh.posArgs[g_sh.posCount++] = strdup(argv[i++]);
        FILE* f = fopen(scriptPath, "r");
        if (f == NULL) {
            fprintf(stderr, "sh: cannot open %s: %s\n", scriptPath, strerror(errno));
            return 127;
        }
        char buf[16384];
        size_t n = fread(buf, 1U, sizeof(buf) - 1U, f);
        buf[n]   = '\0';
        (void)fclose(f);
        int rc = sh_eval_script(buf);
        if (g_sh.trapExit != NULL)
            (void)sh_eval_script(g_sh.trapExit);
        return g_sh.exitRequested ? g_sh.exitCode : rc;
    }

    if (isatty(STDIN_FILENO))
        g_sh.interactive = 1;

    char line[SH_BUF_SIZE];
    int rc = 0;
    for (;;) {
        if (g_sh.interactive) {
            const char* ps1 = sh_get_var("PS1");
            fputs(ps1 != NULL ? ps1 : "$ ", stdout);
            (void)fflush(stdout);
        }
        if (fgets(line, (int)sizeof(line), stdin) == NULL)
            break;
        rc = sh_eval_script(line);
        if (g_sh.exitRequested)
            break;
    }
    if (g_sh.trapExit != NULL)
        (void)sh_eval_script(g_sh.trapExit);
    return g_sh.exitRequested ? g_sh.exitCode : rc;
}
