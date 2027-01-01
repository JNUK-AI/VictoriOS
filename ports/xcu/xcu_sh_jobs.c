/* Sovereign POSIX.1-2024 shell arithmetic and word expansion helpers. */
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

/* --- Arithmetic evaluator --- */
typedef struct {
    const char* s;
    size_t pos;
    int err;
    int depth;
} ShArith;

static void sha_skip(ShArith* a)
{
    while (a->s[a->pos] == ' ' || a->s[a->pos] == '\t')
        ++a->pos;
}

static long long sha_or(ShArith* a);

static long long sha_primary(ShArith* a)
{
    if (a->depth >= 64) {
        a->err = 1;
        return 0;
    }
    ++a->depth;
    sha_skip(a);
    char ch = a->s[a->pos];
    if (ch == '(') {
        ++a->pos;
        long long v = sha_or(a);
        sha_skip(a);
        if (a->s[a->pos] != ')') {
            a->err = 1;
            --a->depth;
            return 0;
        }
        ++a->pos;
        --a->depth;
        return v;
    }
    if (sh_is_name_start(ch)) {
        char name[64];
        size_t nl = 0U;
        while (sh_is_name_char(a->s[a->pos]) && nl + 1U < sizeof(name))
            name[nl++] = a->s[a->pos++];
        name[nl]        = '\0';
        const char* val = sh_get_var(name);
        --a->depth;
        return (val != NULL && val[0] != '\0') ? strtoll(val, NULL, 0) : 0;
    }
    if (isdigit((unsigned char)ch)) {
        char* end   = NULL;
        long long v = strtoll(a->s + a->pos, &end, 0);
        if (end == a->s + a->pos) {
            a->err = 1;
            --a->depth;
            return 0;
        }
        a->pos = (size_t)(end - a->s);
        --a->depth;
        return v;
    }
    a->err = 1;
    --a->depth;
    return 0;
}

static long long sha_unary(ShArith* a)
{
    if (a->depth >= 64) {
        a->err = 1;
        return 0;
    }
    ++a->depth;
    sha_skip(a);
    char ch     = a->s[a->pos];
    long long v = 0;
    if (ch == '+') {
        ++a->pos;
        v = sha_unary(a);
    } else if (ch == '-') {
        ++a->pos;
        v = (long long)(0ULL - (unsigned long long)sha_unary(a));
    } else if (ch == '!') {
        ++a->pos;
        v = !sha_unary(a);
    } else if (ch == '~') {
        ++a->pos;
        v = ~sha_unary(a);
    } else {
        v = sha_primary(a);
    }
    --a->depth;
    return v;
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
            l = (long long)((unsigned long long)l * (unsigned long long)r);
        else if (r == 0 || (l == LLONG_MIN && r == -1)) {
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
        if (op == '+')
            l = (long long)((unsigned long long)l + (unsigned long long)r);
        else
            l = (long long)((unsigned long long)l - (unsigned long long)r);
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
            long long r = sha_add(a);
            if (r < 0 || r >= 64) {
                a->err = 1;
                return 0;
            }
            l = (long long)((unsigned long long)l << (unsigned int)r);
        } else if (strncmp(a->s + a->pos, ">>", 2U) == 0) {
            a->pos += 2U;
            long long r = sha_add(a);
            if (r < 0 || r >= 64) {
                a->err = 1;
                return 0;
            }
            l = (long long)((unsigned long long)l >> (unsigned int)r);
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
            l           = (l != 0 && r != 0);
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
            l           = (l != 0 || r != 0);
        } else
            break;
    }
    return l;
}

int sh_eval_arith_str(const char* expr, long long* out)
{
    ShArith a;
    a.s         = expr;
    a.pos       = 0U;
    a.err       = 0;
    a.depth     = 0;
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
        int rc           = sh_eval_script(cmd);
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
void sh_append(char* dst, size_t* pos, size_t cap, const char* s)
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
    int lenMode   = 0;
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
    name[nl]        = '\0';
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

int sh_expand_word(const char* raw, char* out, size_t outCap, int* hasUnquotedGlob)
{
    size_t pos       = 0U;
    out[0]           = '\0';
    *hasUnquotedGlob = 0;
    const char* p    = raw;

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
                        int nd  = 0;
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
                        int nd  = 1;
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
