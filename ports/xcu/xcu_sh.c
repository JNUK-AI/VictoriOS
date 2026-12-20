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

#define SH_MAX_ARGS 128
#define SH_MAX_REDIRS 16
#define SH_MAX_VARS 128
#define SH_MAX_FUNCS 32
#define SH_MAX_POS 64
#define SH_BUF_SIZE 8192

typedef struct {
    char* name;
    char* value;
    int exported;
    int readonly;
} ShVar;

typedef struct {
    char* name;
    char* body;
} ShFunc;

typedef struct {
    int lastStatus;
    int optErrexit;
    int optNounset;
    int optXtrace;
    int optNoglob;
    int optPipefail;
    int interactive;
    int exitRequested;
    int exitCode;
    int returnRequested;
    int returnCode;
    int breakCount;
    int continueCount;
    char* arg0;
    char* posArgs[SH_MAX_POS];
    int posCount;
    ShVar vars[SH_MAX_VARS];
    int varCount;
    ShFunc funcs[SH_MAX_FUNCS];
    int funcCount;
    char* trapExit;
} ShState;

static ShState g_sh;

static void sh_set_var(const char* name, const char* value, int doExport)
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
        ShVar* v = &g_sh.vars[g_sh.varCount++];
        v->name = strdup(name);
        v->value = strdup(value != NULL ? value : "");
        v->exported = doExport;
        v->readonly = 0;
        if (doExport)
            (void)setenv(name, v->value, 1);
    }
}

static const char* sh_get_var(const char* name)
{
    for (int i = 0; i < g_sh.varCount; ++i) {
        if (strcmp(g_sh.vars[i].name, name) == 0)
            return g_sh.vars[i].value;
    }
    return getenv(name);
}

static void sh_unset_var(const char* name)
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

static void sh_set_func(const char* name, const char* body)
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

static const char* sh_get_func(const char* name)
{
    for (int i = 0; i < g_sh.funcCount; ++i) {
        if (strcmp(g_sh.funcs[i].name, name) == 0)
            return g_sh.funcs[i].body;
    }
    return NULL;
}

static int sh_hex_val(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F')
        return 10 + (c - 'A');
    return -1;
}

static int sh_is_name_start(char c)
{
    return isalpha((unsigned char)c) || c == '_';
}

static int sh_is_name_char(char c)
{
    return isalnum((unsigned char)c) || c == '_';
}

static int sh_eval_script(const char* script);

/* --- Arithmetic evaluator --- */
typedef struct {
    const char* s;
    size_t pos;
    int err;
} ShArith;

static void sha_skip(ShArith* a)
{
    while (a->s[a->pos] == ' ' || a->s[a->pos] == '\t')
        ++a->pos;
}

static long long sha_or(ShArith* a);

static long long sha_primary(ShArith* a)
{
    sha_skip(a);
    char ch = a->s[a->pos];
    if (ch == '(') {
        ++a->pos;
        long long v = sha_or(a);
        sha_skip(a);
        if (a->s[a->pos] != ')') {
            a->err = 1;
            return 0;
        }
        ++a->pos;
        return v;
    }
    if (sh_is_name_start(ch)) {
        char name[64];
        size_t nl = 0U;
        while (sh_is_name_char(a->s[a->pos]) && nl + 1U < sizeof(name))
            name[nl++] = a->s[a->pos++];
        name[nl] = '\0';
        const char* val = sh_get_var(name);
        return (val != NULL && val[0] != '\0') ? strtoll(val, NULL, 0) : 0;
    }
    if (isdigit((unsigned char)ch)) {
        char* end = NULL;
        long long v = strtoll(a->s + a->pos, &end, 0);
        if (end == a->s + a->pos) {
            a->err = 1;
            return 0;
        }
        a->pos = (size_t)(end - a->s);
        return v;
    }
    a->err = 1;
    return 0;
}

static long long sha_unary(ShArith* a)
{
    sha_skip(a);
    char ch = a->s[a->pos];
    if (ch == '+') {
        ++a->pos;
        return sha_unary(a);
    }
    if (ch == '-') {
        ++a->pos;
        return -sha_unary(a);
    }
    if (ch == '!') {
        ++a->pos;
        return !sha_unary(a);
    }
    if (ch == '~') {
        ++a->pos;
        return ~sha_unary(a);
    }
    return sha_primary(a);
}

static long long sha_mul(ShArith* a)
{
    long long l = sha_unary(a);
    while (!a->err) {
        sha_skip(a);
        char op = a->s[a->pos];
        if (op != '*' && op != '/' && op != '%')
            break;
        ++a->pos;
        long long r = sha_unary(a);
        if (op == '*')
            l *= r;
        else if (r == 0) {
            a->err = 1;
            return 0;
        } else if (op == '/')
            l /= r;
        else
            l %= r;
    }
    return l;
}

static long long sha_add(ShArith* a)
{
    long long l = sha_mul(a);
    while (!a->err) {
        sha_skip(a);
        char op = a->s[a->pos];
        if (op != '+' && op != '-')
            break;
        ++a->pos;
        long long r = sha_mul(a);
        l = (op == '+') ? (l + r) : (l - r);
    }
    return l;
}

static long long sha_shift(ShArith* a)
{
    long long l = sha_add(a);
    while (!a->err) {
        sha_skip(a);
        if (strncmp(a->s + a->pos, "<<", 2U) == 0) {
            a->pos += 2U;
            l <<= sha_add(a);
        } else if (strncmp(a->s + a->pos, ">>", 2U) == 0) {
            a->pos += 2U;
            l >>= sha_add(a);
        } else
            break;
    }
    return l;
}

static long long sha_cmp(ShArith* a)
{
    long long l = sha_shift(a);
    while (!a->err) {
        sha_skip(a);
        if (strncmp(a->s + a->pos, "<=", 2U) == 0) {
            a->pos += 2U;
            l = (l <= sha_shift(a));
        } else if (strncmp(a->s + a->pos, ">=", 2U) == 0) {
            a->pos += 2U;
            l = (l >= sha_shift(a));
        } else if (strncmp(a->s + a->pos, "==", 2U) == 0) {
            a->pos += 2U;
            l = (l == sha_shift(a));
        } else if (strncmp(a->s + a->pos, "!=", 2U) == 0) {
            a->pos += 2U;
            l = (l != sha_shift(a));
        } else if (a->s[a->pos] == '<') {
            ++a->pos;
            l = (l < sha_shift(a));
        } else if (a->s[a->pos] == '>') {
            ++a->pos;
            l = (l > sha_shift(a));
        } else
            break;
    }
    return l;
}

static long long sha_band(ShArith* a)
{
    long long l = sha_cmp(a);
    while (!a->err) {
        sha_skip(a);
        if (a->s[a->pos] == '&' && a->s[a->pos + 1] != '&') {
            ++a->pos;
            l &= sha_cmp(a);
        } else
            break;
    }
    return l;
}

static long long sha_bxor(ShArith* a)
{
    long long l = sha_band(a);
    while (!a->err) {
        sha_skip(a);
        if (a->s[a->pos] == '^') {
            ++a->pos;
            l ^= sha_band(a);
        } else
            break;
    }
    return l;
}

static long long sha_bor(ShArith* a)
{
    long long l = sha_bxor(a);
    while (!a->err) {
        sha_skip(a);
        if (a->s[a->pos] == '|' && a->s[a->pos + 1] != '|') {
            ++a->pos;
            l |= sha_bxor(a);
        } else
            break;
    }
    return l;
}

static long long sha_and(ShArith* a)
{
    long long l = sha_bor(a);
    while (!a->err) {
        sha_skip(a);
        if (strncmp(a->s + a->pos, "&&", 2U) == 0) {
            a->pos += 2U;
            long long r = sha_bor(a);
            l = (l != 0 && r != 0);
        } else
            break;
    }
    return l;
}

static long long sha_or(ShArith* a)
{
    long long l = sha_and(a);
    while (!a->err) {
        sha_skip(a);
        if (strncmp(a->s + a->pos, "||", 2U) == 0) {
            a->pos += 2U;
            long long r = sha_and(a);
            l = (l != 0 || r != 0);
        } else
            break;
    }
    return l;
}

static int sh_eval_arith_str(const char* expr, long long* out)
{
    ShArith a;
    a.s = expr;
    a.pos = 0U;
    a.err = 0;
    long long v = sha_or(&a);
    sha_skip(&a);
    if (a.err)
        return -1;
    *out = v;
    return 0;
}

/* --- Command substitution capture --- */
static void sh_capture_cmd(const char* cmd, char* out, size_t* outPos, size_t outCap)
{
    int pfd[2];
    if (pipe(pfd) != 0)
        return;
    pid_t pid = fork();
    if (pid == 0) {
        (void)close(pfd[0]);
        (void)dup2(pfd[1], STDOUT_FILENO);
        (void)close(pfd[1]);
        g_sh.interactive = 0;
        int rc = sh_eval_script(cmd);
        (void)fflush(stdout);
        (void)fflush(stderr);
        _exit(rc);
    }
    (void)close(pfd[1]);
    size_t start = *outPos;
    while (*outPos + 1U < outCap) {
        ssize_t r = read(pfd[0], out + *outPos, outCap - 1U - *outPos);
        if (r <= 0)
            break;
        *outPos += (size_t)r;
    }
    (void)close(pfd[0]);
    if (pid > 0) {
        int st = 0;
        (void)waitpid(pid, &st, 0);
        if (WIFEXITED(st))
            g_sh.lastStatus = WEXITSTATUS(st);
    }
    while (*outPos > start && out[*outPos - 1U] == '\n')
        --(*outPos);
    out[*outPos] = '\0';
}

/* --- Word expansion --- */
static void sh_append(char* dst, size_t* pos, size_t cap, const char* s)
{
    if (s == NULL)
        return;
    while (*s != '\0' && *pos + 1U < cap)
        dst[(*pos)++] = *s++;
    dst[*pos] = '\0';
}

static void sh_expand_param(const char* inner, char* out, size_t* outPos, size_t outCap)
{
    char tmp[128];
    int lenMode = 0;
    const char* p = inner;
    if (*p == '#' && p[1] != '\0') {
        lenMode = 1;
        ++p;
    }
    if (*p == '?' && p[1] == '\0') {
        snprintf(tmp, sizeof(tmp), "%d", g_sh.lastStatus);
        sh_append(out, outPos, outCap, tmp);
        return;
    }
    if (*p == '$' && p[1] == '\0') {
        snprintf(tmp, sizeof(tmp), "%d", (int)getpid());
        sh_append(out, outPos, outCap, tmp);
        return;
    }
    if (*p == '#' && p[1] == '\0') {
        snprintf(tmp, sizeof(tmp), "%d", g_sh.posCount);
        sh_append(out, outPos, outCap, tmp);
        return;
    }
    if ((*p == '@' || *p == '*') && p[1] == '\0') {
        for (int i = 0; i < g_sh.posCount; ++i) {
            if (i > 0)
                sh_append(out, outPos, outCap, " ");
            sh_append(out, outPos, outCap, g_sh.posArgs[i]);
        }
        return;
    }
    if (isdigit((unsigned char)*p) && p[1] == '\0') {
        int idx = *p - '0';
        if (idx == 0)
            sh_append(out, outPos, outCap, g_sh.arg0 != NULL ? g_sh.arg0 : "sh");
        else if (idx <= g_sh.posCount)
            sh_append(out, outPos, outCap, g_sh.posArgs[idx - 1]);
        return;
    }
    char name[128];
    size_t nl = 0U;
    while (sh_is_name_char(*p) && nl + 1U < sizeof(name))
        name[nl++] = *p++;
    name[nl] = '\0';
    const char* val = sh_get_var(name);
    if (lenMode) {
        snprintf(tmp, sizeof(tmp), "%zu", val != NULL ? strlen(val) : 0U);
        sh_append(out, outPos, outCap, tmp);
        return;
    }
    if (*p == '\0') {
        if (val != NULL)
            sh_append(out, outPos, outCap, val);
        return;
    }
    if (strncmp(p, ":-", 2U) == 0) {
        sh_append(out, outPos, outCap, (val != NULL && val[0] != '\0') ? val : p + 2);
    } else if (*p == '-') {
        sh_append(out, outPos, outCap, (val != NULL) ? val : p + 1);
    } else if (strncmp(p, ":=", 2U) == 0) {
        if (val == NULL || val[0] == '\0') {
            sh_set_var(name, p + 2, 0);
            sh_append(out, outPos, outCap, p + 2);
        } else {
            sh_append(out, outPos, outCap, val);
        }
    } else if (strncmp(p, ":+", 2U) == 0) {
        if (val != NULL && val[0] != '\0')
            sh_append(out, outPos, outCap, p + 2);
    } else if (strncmp(p, "##", 2U) == 0 || *p == '#') {
        const char* pat = (*p == '#' && p[1] == '#') ? p + 2 : p + 1;
        if (val != NULL) {
            size_t vl = strlen(val);
            size_t pl = strlen(pat);
            if (pl > 0U && strncmp(val, pat, pl) == 0 && pl <= vl)
                sh_append(out, outPos, outCap, val + pl);
            else
                sh_append(out, outPos, outCap, val);
        }
    } else if (strncmp(p, "%%", 2U) == 0 || *p == '%') {
        const char* pat = (*p == '%' && p[1] == '%') ? p + 2 : p + 1;
        if (val != NULL) {
            size_t vl = strlen(val);
            size_t pl = strlen(pat);
            if (pl > 0U && vl >= pl && strcmp(val + vl - pl, pat) == 0) {
                char cut[1024];
                size_t keep = vl - pl < sizeof(cut) - 1U ? vl - pl : sizeof(cut) - 1U;
                memcpy(cut, val, keep);
                cut[keep] = '\0';
                sh_append(out, outPos, outCap, cut);
            } else {
                sh_append(out, outPos, outCap, val);
            }
        }
    } else if (val != NULL) {
        sh_append(out, outPos, outCap, val);
    }
}

static int sh_expand_word(const char* raw, char* out, size_t outCap, int* hasUnquotedGlob)
{
    size_t pos = 0U;
    out[0] = '\0';
    *hasUnquotedGlob = 0;
    const char* p = raw;

    if (*p == '~' && (p[1] == '\0' || p[1] == '/')) {
        const char* home = sh_get_var("HOME");
        sh_append(out, &pos, outCap, home != NULL ? home : "/");
        ++p;
    }

    int inDquote = 0;
    while (*p != '\0' && pos + 1U < outCap) {
        if (*p == '\\' && p[1] != '\0' && (!inDquote || strchr("$\"\\`", p[1]) != NULL)) {
            out[pos++] = p[1];
            p += 2;
            continue;
        }
        if (*p == '\'' && !inDquote) {
            ++p;
            while (*p != '\0' && *p != '\'' && pos + 1U < outCap)
                out[pos++] = *p++;
            if (*p == '\'')
                ++p;
            continue;
        }
        if (*p == '"') {
            inDquote = !inDquote;
            ++p;
            continue;
        }
        if (*p == '$' && p[1] == '\'' && !inDquote) {
            /* Issue 8 ANSI-C quoting: $'...' */
            p += 2;
            while (*p != '\0' && *p != '\'' && pos + 1U < outCap) {
                if (*p == '\\' && p[1] != '\0') {
                    ++p;
                    switch (*p) {
                    case 'a':
                        out[pos++] = '\a';
                        break;
                    case 'b':
                        out[pos++] = '\b';
                        break;
                    case 'e':
                        out[pos++] = '\x1b';
                        break;
                    case 'f':
                        out[pos++] = '\f';
                        break;
                    case 'n':
                        out[pos++] = '\n';
                        break;
                    case 'r':
                        out[pos++] = '\r';
                        break;
                    case 't':
                        out[pos++] = '\t';
                        break;
                    case 'v':
                        out[pos++] = '\v';
                        break;
                    case '\\':
                        out[pos++] = '\\';
                        break;
                    case '\'':
                        out[pos++] = '\'';
                        break;
                    case '"':
                        out[pos++] = '"';
                        break;
                    case 'x': {
                        int val = 0;
                        int nd = 0;
                        while (nd < 2) {
                            int d = sh_hex_val(p[1]);
                            if (d < 0)
                                break;
                            val = (val << 4) | d;
                            ++p;
                            ++nd;
                        }
                        if (nd > 0)
                            out[pos++] = (char)(val & 0xFF);
                        break;
                    }
                    case '0':
                    case '1':
                    case '2':
                    case '3':
                    case '4':
                    case '5':
                    case '6':
                    case '7': {
                        int val = *p - '0';
                        int nd = 1;
                        while (nd < 3 && p[1] >= '0' && p[1] <= '7') {
                            val = (val << 3) | (p[1] - '0');
                            ++p;
                            ++nd;
                        }
                        out[pos++] = (char)(val & 0xFF);
                        break;
                    }
                    default:
                        out[pos++] = '\\';
                        if (pos + 1U < outCap)
                            out[pos++] = *p;
                        break;
                    }
                    ++p;
                } else {
                    out[pos++] = *p++;
                }
            }
            if (*p == '\'')
                ++p;
            continue;
        }
        if (*p == '$' && p[1] == '(' && p[2] == '(') {
            p += 3;
            char expr[512];
            size_t el = 0U;
            int depth = 0;
            while (*p != '\0' && el + 1U < sizeof(expr)) {
                if (p[0] == ')' && p[1] == ')' && depth == 0) {
                    p += 2;
                    break;
                }
                if (*p == '(')
                    ++depth;
                else if (*p == ')')
                    --depth;
                expr[el++] = *p++;
            }
            expr[el] = '\0';
            char expExpr[512];
            int dummy = 0;
            (void)sh_expand_word(expr, expExpr, sizeof(expExpr), &dummy);
            long long val = 0;
            if (sh_eval_arith_str(expExpr, &val) == 0) {
                char num[32];
                snprintf(num, sizeof(num), "%lld", val);
                sh_append(out, &pos, outCap, num);
            }
            continue;
        }
        if (*p == '$' && p[1] == '(') {
            p += 2;
            char cmd[2048];
            size_t cl = 0U;
            int depth = 1;
            while (*p != '\0' && cl + 1U < sizeof(cmd)) {
                if (*p == '(')
                    ++depth;
                else if (*p == ')') {
                    --depth;
                    if (depth == 0) {
                        ++p;
                        break;
                    }
                }
                cmd[cl++] = *p++;
            }
            cmd[cl] = '\0';
            sh_capture_cmd(cmd, out, &pos, outCap);
            continue;
        }
        if (*p == '`') {
            ++p;
            char cmd[2048];
            size_t cl = 0U;
            while (*p != '\0' && *p != '`' && cl + 1U < sizeof(cmd))
                cmd[cl++] = *p++;
            cmd[cl] = '\0';
            if (*p == '`')
                ++p;
            sh_capture_cmd(cmd, out, &pos, outCap);
            continue;
        }
        if (*p == '$' && p[1] == '{') {
            p += 2;
            char inner[512];
            size_t il = 0U;
            while (*p != '\0' && *p != '}' && il + 1U < sizeof(inner))
                inner[il++] = *p++;
            inner[il] = '\0';
            if (*p == '}')
                ++p;
            sh_expand_param(inner, out, &pos, outCap);
            continue;
        }
        if (*p == '$') {
            ++p;
            if (*p == '?' || *p == '$' || *p == '#' || *p == '@' || *p == '*' || isdigit((unsigned char)*p)) {
                char single[2] = { *p++, '\0' };
                sh_expand_param(single, out, &pos, outCap);
            } else if (sh_is_name_start(*p)) {
                char name[128];
                size_t nl = 0U;
                while (sh_is_name_char(*p) && nl + 1U < sizeof(name))
                    name[nl++] = *p++;
                name[nl] = '\0';
                sh_expand_param(name, out, &pos, outCap);
            } else {
                out[pos++] = '$';
            }
            continue;
        }
        if (!inDquote && (*p == '*' || *p == '?' || *p == '['))
            *hasUnquotedGlob = 1;
        out[pos++] = *p++;
    }
    out[pos] = '\0';
    return 0;
}

/* --- Built-in commands --- */
static int sh_builtin_read(int argc, char** argv)
{
    int delim = '\n';
    int i = 1;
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
        ssize_t r = read(STDIN_FILENO, &ch, 1U);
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
            g_sh.posCount = 0;
            while (i < argc && g_sh.posCount < SH_MAX_POS) {
                free(g_sh.posArgs[g_sh.posCount]);
                g_sh.posArgs[g_sh.posCount++] = strdup(argv[i++]);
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

static int sh_run_builtin(int argc, char** argv, int* handled)
{
    const char* cmd = argv[0];
    *handled = 1;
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
        g_sh.exitCode = (argc > 1) ? (int)strtol(argv[1], NULL, 10) : g_sh.lastStatus;
        return g_sh.exitCode;
    }
    if (strcmp(cmd, "return") == 0) {
        g_sh.returnRequested = 1;
        g_sh.returnCode = (argc > 1) ? (int)strtol(argv[1], NULL, 10) : g_sh.lastStatus;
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
    if (strcmp(cmd, "unset") == 0) {
        for (int i = 1; i < argc; ++i)
            sh_unset_var(argv[i]);
        return 0;
    }
    if (strcmp(cmd, "shift") == 0) {
        int n = (argc > 1) ? (int)strtol(argv[1], NULL, 10) : 1;
        if (n < 0 || n > g_sh.posCount)
            return 1;
        for (int i = 0; i < n; ++i)
            free(g_sh.posArgs[i]);
        for (int i = n; i < g_sh.posCount; ++i)
            g_sh.posArgs[i - n] = g_sh.posArgs[i];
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
        buf[0] = '\0';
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
        buf[n] = '\0';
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
    if (strcmp(cmd, "type") == 0 && argc > 1) {
        if (xcu_lookup(argv[1]) != NULL)
            printf("%s is /bin/%s\n", argv[1], argv[1]);
        else
            printf("%s: not found\n", argv[1]);
        return 0;
    }
    if (strcmp(cmd, "command") == 0 && argc > 1) {
        if (strcmp(argv[1], "-v") == 0 && argc > 2) {
            if (xcu_lookup(argv[2]) != NULL) {
                printf("/bin/%s\n", argv[2]);
                return 0;
            }
            return 1;
        }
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
    if (strcmp(cmd, "alias") == 0 || strcmp(cmd, "unalias") == 0
        || strcmp(cmd, "hash") == 0 || strcmp(cmd, "ulimit") == 0
        || strcmp(cmd, "times") == 0) {
        return 0;
    }
    *handled = 0;
    return 0;
}

typedef struct {
    int fd;
    int targetFd;
    char target[PATH_MAX];
    int mode; /* 0=in, 1=out, 2=append, 3=dup */
} ShRedir;

static int sh_apply_redirs(ShRedir* redirs, int nRedirs, int saved[SH_MAX_REDIRS])
{
    for (int i = 0; i < nRedirs; ++i) {
        saved[i] = dup(redirs[i].fd);
        if (redirs[i].mode == 3) {
            if (redirs[i].targetFd < 0)
                (void)close(redirs[i].fd);
            else
                (void)dup2(redirs[i].targetFd, redirs[i].fd);
            continue;
        }
        int flags = (redirs[i].mode == 0) ? O_RDONLY
                                          : (O_WRONLY | O_CREAT | (redirs[i].mode == 2 ? O_APPEND : O_TRUNC));
        int fd = open(redirs[i].target, flags, 0666);
        if (fd < 0) {
            fprintf(stderr, "sh: %s: %s\n", redirs[i].target, strerror(errno));
            return -1;
        }
        if (fd != redirs[i].fd) {
            (void)dup2(fd, redirs[i].fd);
            (void)close(fd);
        }
    }
    return 0;
}

static void sh_restore_redirs(ShRedir* redirs, int nRedirs, int saved[SH_MAX_REDIRS])
{
    for (int i = nRedirs - 1; i >= 0; --i) {
        if (saved[i] >= 0) {
            (void)dup2(saved[i], redirs[i].fd);
            (void)close(saved[i]);
        }
    }
}

static int sh_parse_simple(const char* cmd, char* argv[], int* argcOut, ShRedir redirs[], int* nRedirsOut, int* isAssignOnly)
{
    int argc = 0;
    int nRedirs = 0;
    const char* p = cmd;
    while (*p != '\0') {
        while (*p == ' ' || *p == '\t')
            ++p;
        if (*p == '\0' || *p == '#')
            break;

        int fd = -1;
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
                p = op + 2;
            } else if (op[0] == '>' && op[1] == '&') {
                r.mode = 3;
                p = op + 2;
                r.targetFd = (*p == '-') ? -1 : (int)strtol(p, (char**)&p, 10);
                if (nRedirs < SH_MAX_REDIRS)
                    redirs[nRedirs++] = r;
                continue;
            } else if (op[0] == '<' && op[1] == '&') {
                r.mode = 3;
                p = op + 2;
                r.targetFd = (*p == '-') ? -1 : (int)strtol(p, (char**)&p, 10);
                if (nRedirs < SH_MAX_REDIRS)
                    redirs[nRedirs++] = r;
                continue;
            } else {
                r.mode = (*op == '<') ? 0 : 1;
                p = op + 1;
            }
            while (*p == ' ' || *p == '\t')
                ++p;
            char raw[PATH_MAX];
            size_t rl = 0U;
            while (*p != '\0' && *p != ' ' && *p != '\t' && *p != '<' && *p != '>' && rl + 1U < sizeof(raw))
                raw[rl++] = *p++;
            raw[rl] = '\0';
            int dummy = 0;
            (void)sh_expand_word(raw, r.target, sizeof(r.target), &dummy);
            if (nRedirs < SH_MAX_REDIRS)
                redirs[nRedirs++] = r;
            continue;
        }

        char raw[2048];
        size_t rl = 0U;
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
                    quote = 3U;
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
    argv[argc] = NULL;
    *argcOut = argc;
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
            *eq = '\0';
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

    XcuMainFn appletFn = xcu_lookup(argv[0]);
    if (inSubshell) {
        if (nRedirs > 0 && sh_apply_redirs(redirs, nRedirs, saved) != 0)
            _exit(1);
        if (appletFn != NULL) {
            optind = 1;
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
            optind = 1;
            int arc = appletFn(argc, argv);
            (void)fflush(stdout);
            (void)fflush(stderr);
            _exit(arc);
        }
        execvp(argv[0], argv);
        fprintf(stderr, "sh: %s: not found\n", argv[0]);
        _exit(errno == ENOENT ? 127 : 126);
    } else {
        int st = 0;
        (void)waitpid(pid, &st, 0);
        if (WIFEXITED(st))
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
    int count = 0;
    size_t slen = strlen(sep);
    const char* start = s;
    const char* p = s;
    uint8_t quote = 0U;
    int paren = 0;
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
                size_t len = (size_t)(p - start);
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
    int n = sh_split_top(line, "|", stages, 16, 1);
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
        int lastRc = 0;
        int firstFail = 0;
        for (int i = 0; i < n; ++i) {
            int st = 0;
            (void)waitpid(pids[i], &st, 0);
            int code = WIFEXITED(st) ? WEXITSTATUS(st) : 128;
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
    int rc = 0;
    int runNext = 1;
    while (*p != '\0') {
        while (*p == ' ' || *p == '\t')
            ++p;
        if (*p == '\0')
            break;
        const char* start = p;
        uint8_t quote = 0U;
        int paren = 0;
        int brace = 0;
        int opType = 0; /* 0=end, 1=&&, 2=|| */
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
                else if (*p == '{' && (p == start || p[-1] == ' ' || p[-1] == '\t') && (p[1] == ' ' || p[1] == '\t' || p[1] == '\n'))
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
            seg[len] = '\0';
            rc = sh_exec_pipeline(seg);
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

static int sh_eval_script(const char* script)
{
    if (script == NULL)
        return 0;
    const char* p = script;
    int rc = g_sh.lastStatus;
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
        const char* nl = strchr(p, '\n');
        if (paren != NULL && (nl == NULL || paren < nl) && sh_is_name_start(*p)) {
            size_t nlen = (size_t)(paren - p);
            int valid = (nlen > 0U && nlen < 64U);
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
                    char* body = (char*)malloc(blen + 1U);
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
        uint8_t quote = 0U;
        int braceDepth = 0;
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
                else if (*p == '{' && (p == start || p[-1] == ' ' || p[-1] == '\t') && (p[1] == ' ' || p[1] == '\t' || p[1] == '\n'))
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
            stmt[len] = '\0';
            rc = sh_exec_andor(stmt);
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
    int i = 1;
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
        g_sh.arg0 = (char*)scriptPath;
        while (i < argc && g_sh.posCount < SH_MAX_POS)
            g_sh.posArgs[g_sh.posCount++] = strdup(argv[i++]);
        FILE* f = fopen(scriptPath, "r");
        if (f == NULL) {
            fprintf(stderr, "sh: cannot open %s: %s\n", scriptPath, strerror(errno));
            return 127;
        }
        char buf[16384];
        size_t n = fread(buf, 1U, sizeof(buf) - 1U, f);
        buf[n] = '\0';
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
