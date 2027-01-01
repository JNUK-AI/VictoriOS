/* First-party POSIX.1-2024 m4 macro processor. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_MACROS 128
#define MAX_NAME 64
#define MAX_VAL 512
#define MAX_ARGS 16
#define MAX_OUT 16384
#define MAX_DIVERSIONS 10

typedef struct {
    char name[MAX_NAME];
    char val[MAX_VAL];
    int used;
} Macro;

static Macro g_macros[MAX_MACROS];
static char g_quoteL[16] = "`";
static char g_quoteR[16] = "'";
static char g_comL[16]   = "#";
static char g_comR[16]   = "\n";
static char g_wrap[2048] = "";
static char g_divBuf[MAX_DIVERSIONS][4096];
static size_t g_divLen[MAX_DIVERSIONS];
static int g_curDiv    = 0;
static int g_syncLines = 0;

static void emitStr(const char* s, char* out, size_t outCap, size_t* outLen)
{
    if (g_curDiv < 0 || g_curDiv >= MAX_DIVERSIONS)
        return;
    const size_t len = strlen(s);
    if (g_curDiv == 0) {
        const size_t room = outCap > *outLen + 1U ? outCap - *outLen - 1U : 0U;
        const size_t n    = len < room ? len : room;
        memcpy(out + *outLen, s, n);
        *outLen += n;
        out[*outLen] = '\0';
    } else {
        const size_t room = sizeof(g_divBuf[g_curDiv]) - g_divLen[g_curDiv] - 1U;
        const size_t n    = len < room ? len : room;
        memcpy(g_divBuf[g_curDiv] + g_divLen[g_curDiv], s, n);
        g_divLen[g_curDiv] += n;
        g_divBuf[g_curDiv][g_divLen[g_curDiv]] = '\0';
    }
}

static Macro* findMacro(const char* name)
{
    for (int i = 0; i < MAX_MACROS; ++i) {
        if (g_macros[i].used && strcmp(g_macros[i].name, name) == 0)
            return &g_macros[i];
    }
    return NULL;
}

static void defineMacro(const char* name, const char* val)
{
    if (name == NULL || name[0] == '\0')
        return;
    Macro* m = findMacro(name);
    if (m == NULL) {
        for (int i = 0; i < MAX_MACROS; ++i) {
            if (!g_macros[i].used) {
                m = &g_macros[i];
                break;
            }
        }
    }
    if (m == NULL)
        return;
    m->used = 1;
    strncpy(m->name, name, MAX_NAME - 1U);
    m->name[MAX_NAME - 1U] = '\0';
    strncpy(m->val, val != NULL ? val : "", MAX_VAL - 1U);
    m->val[MAX_VAL - 1U] = '\0';
}

static void undefMacro(const char* name)
{
    Macro* m = findMacro(name);
    if (m != NULL)
        m->used = 0;
}

/* Bounded recursive-descent integer expression evaluator for eval(). */
static const char* g_ep = NULL;

static void epSkip(void)
{
    while (*g_ep == ' ' || *g_ep == '\t' || *g_ep == '\n')
        ++g_ep;
}

static int64_t parseOr(int d);

static int64_t parsePrim(int d)
{
    if (d > 20)
        return 0;
    epSkip();
    if (*g_ep == '(') {
        ++g_ep;
        const int64_t v = parseOr(d + 1);
        epSkip();
        if (*g_ep == ')')
            ++g_ep;
        return v;
    }
    char* end       = NULL;
    const int64_t v = strtoll(g_ep, &end, 0);
    g_ep            = end;
    return v;
}

static int64_t parseUnary(int d)
{
    if (d > 20)
        return 0;
    epSkip();
    if (*g_ep == '-') {
        ++g_ep;
        return (int64_t)(0ULL - (uint64_t)parseUnary(d + 1));
    }
    if (*g_ep == '+') {
        ++g_ep;
        return parseUnary(d + 1);
    }
    if (*g_ep == '!') {
        ++g_ep;
        return parseUnary(d + 1) == 0 ? 1 : 0;
    }
    return parsePrim(d + 1);
}

static int64_t parseMul(int d)
{
    int64_t v = parseUnary(d + 1);
    for (int i = 0; i < 32; ++i) {
        epSkip();
        if (*g_ep == '*') {
            ++g_ep;
            v = (int64_t)((uint64_t)v * (uint64_t)parseUnary(d + 1));
        } else if (*g_ep == '/') {
            ++g_ep;
            const int64_t r = parseUnary(d + 1);
            v               = (r != 0 && !(v == INT64_MIN && r == -1)) ? (v / r) : 0;
        } else if (*g_ep == '%') {
            ++g_ep;
            const int64_t r = parseUnary(d + 1);
            v               = (r != 0 && !(v == INT64_MIN && r == -1)) ? (v % r) : 0;
        } else
            break;
    }
    return v;
}

static int64_t parseAdd(int d)
{
    int64_t v = parseMul(d + 1);
    for (int i = 0; i < 32; ++i) {
        epSkip();
        if (*g_ep == '+') {
            ++g_ep;
            v = (int64_t)((uint64_t)v + (uint64_t)parseMul(d + 1));
        } else if (*g_ep == '-') {
            ++g_ep;
            v = (int64_t)((uint64_t)v - (uint64_t)parseMul(d + 1));
        } else
            break;
    }
    return v;
}

static int64_t parseRel(int d)
{
    int64_t v = parseAdd(d + 1);
    for (int i = 0; i < 16; ++i) {
        epSkip();
        if (g_ep[0] == '<' && g_ep[1] == '=') {
            g_ep += 2;
            v = v <= parseAdd(d + 1);
        } else if (g_ep[0] == '>' && g_ep[1] == '=') {
            g_ep += 2;
            v = v >= parseAdd(d + 1);
        } else if (*g_ep == '<') {
            ++g_ep;
            v = v < parseAdd(d + 1);
        } else if (*g_ep == '>') {
            ++g_ep;
            v = v > parseAdd(d + 1);
        } else
            break;
    }
    return v;
}

static int64_t parseEq(int d)
{
    int64_t v = parseRel(d + 1);
    for (int i = 0; i < 16; ++i) {
        epSkip();
        if (g_ep[0] == '=' && g_ep[1] == '=') {
            g_ep += 2;
            v = v == parseRel(d + 1);
        } else if (g_ep[0] == '!' && g_ep[1] == '=') {
            g_ep += 2;
            v = v != parseRel(d + 1);
        } else
            break;
    }
    return v;
}

static int64_t parseAnd(int d)
{
    int64_t v = parseEq(d + 1);
    for (int i = 0; i < 16; ++i) {
        epSkip();
        if (g_ep[0] == '&' && g_ep[1] == '&') {
            g_ep += 2;
            const int64_t r = parseEq(d + 1);
            v               = (v && r) ? 1 : 0;
        } else
            break;
    }
    return v;
}

static int64_t parseOr(int d)
{
    int64_t v = parseAnd(d + 1);
    for (int i = 0; i < 16; ++i) {
        epSkip();
        if (g_ep[0] == '|' && g_ep[1] == '|') {
            g_ep += 2;
            const int64_t r = parseAnd(d + 1);
            v               = (v || r) ? 1 : 0;
        } else
            break;
    }
    return v;
}

static int isIdentStart(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

static int isIdentChar(char c)
{
    return isIdentStart(c) || (c >= '0' && c <= '9');
}

static void processText(const char* src, char* out, size_t outCap, size_t* outLen, int depth);

static size_t collectArgs(const char* src, size_t pos, char args[MAX_ARGS][MAX_VAL], int* nArgs, int depth)
{
    *nArgs = 0;
    if (src[pos] != '(')
        return pos;
    ++pos;
    int cur         = 0;
    size_t w        = 0U;
    int paren       = 0;
    int qDepth      = 0;
    const size_t ql = strlen(g_quoteL);
    const size_t qr = strlen(g_quoteR);
    args[0][0]      = '\0';

    while (src[pos] != '\0') {
        if (ql > 0U && strncmp(src + pos, g_quoteL, ql) == 0) {
            if (qDepth > 0 && w + ql < MAX_VAL - 1U) {
                memcpy(args[cur] + w, g_quoteL, ql);
                w += ql;
            }
            ++qDepth;
            pos += ql;
            continue;
        }
        if (qDepth > 0 && qr > 0U && strncmp(src + pos, g_quoteR, qr) == 0) {
            --qDepth;
            if (qDepth > 0 && w + qr < MAX_VAL - 1U) {
                memcpy(args[cur] + w, g_quoteR, qr);
                w += qr;
            }
            pos += qr;
            continue;
        }
        if (qDepth == 0) {
            if (src[pos] == '(') {
                ++paren;
            } else if (src[pos] == ')') {
                if (paren == 0) {
                    args[cur][w] = '\0';
                    *nArgs       = cur + 1;
                    return pos + 1U;
                }
                --paren;
            } else if (src[pos] == ',' && paren == 0) {
                args[cur][w] = '\0';
                if (cur + 1 < MAX_ARGS) {
                    ++cur;
                    w            = 0U;
                    args[cur][0] = '\0';
                }
                ++pos;
                while (src[pos] == ' ' || src[pos] == '\t' || src[pos] == '\n')
                    ++pos;
                continue;
            }
        }
        if (w + 1U < MAX_VAL)
            args[cur][w++] = src[pos];
        ++pos;
    }
    (void)depth;
    args[cur][w] = '\0';
    *nArgs       = cur + 1;
    return pos;
}

static void expandArg(const char* raw, char* dst, size_t cap, int depth)
{
    const int saved = g_curDiv;
    g_curDiv        = 0;
    size_t len      = 0U;
    dst[0]          = '\0';
    processText(raw, dst, cap, &len, depth + 1);
    g_curDiv = saved;
}

static void expandBuiltinOrMacro(const char* name, char args[MAX_ARGS][MAX_VAL], int nArgs, char* out, size_t outCap,
    size_t* outLen, int depth, const char** pCursor)
{
    char tmp[MAX_VAL];
    if (strcmp(name, "define") == 0) {
        if (nArgs >= 1)
            defineMacro(args[0], nArgs >= 2 ? args[1] : "");
    } else if (strcmp(name, "undefine") == 0) {
        for (int i = 0; i < nArgs; ++i)
            undefMacro(args[i]);
    } else if (strcmp(name, "ifdef") == 0) {
        if (nArgs >= 2) {
            const char* pick = findMacro(args[0]) != NULL ? args[1] : (nArgs >= 3 ? args[2] : "");
            processText(pick, out, outCap, outLen, depth + 1);
        }
    } else if (strcmp(name, "ifelse") == 0) {
        int idx = 0;
        while (idx + 2 < nArgs) {
            if (strcmp(args[idx], args[idx + 1]) == 0) {
                processText(args[idx + 2], out, outCap, outLen, depth + 1);
                return;
            }
            idx += 3;
        }
        if (idx < nArgs)
            processText(args[idx], out, outCap, outLen, depth + 1);
    } else if (strcmp(name, "eval") == 0 && nArgs >= 1) {
        char expanded[MAX_VAL];
        expandArg(args[0], expanded, sizeof(expanded), depth);
        g_ep              = expanded;
        const int64_t val = parseOr(0);
        snprintf(tmp, sizeof(tmp), "%lld", (long long)val);
        emitStr(tmp, out, outCap, outLen);
    } else if (strcmp(name, "incr") == 0 && nArgs >= 1) {
        char expanded[MAX_VAL];
        expandArg(args[0], expanded, sizeof(expanded), depth);
        snprintf(tmp, sizeof(tmp), "%ld", strtol(expanded, NULL, 10) + 1L);
        emitStr(tmp, out, outCap, outLen);
    } else if (strcmp(name, "decr") == 0 && nArgs >= 1) {
        char expanded[MAX_VAL];
        expandArg(args[0], expanded, sizeof(expanded), depth);
        snprintf(tmp, sizeof(tmp), "%ld", strtol(expanded, NULL, 10) - 1L);
        emitStr(tmp, out, outCap, outLen);
    } else if (strcmp(name, "len") == 0 && nArgs >= 1) {
        snprintf(tmp, sizeof(tmp), "%zu", strlen(args[0]));
        emitStr(tmp, out, outCap, outLen);
    } else if (strcmp(name, "index") == 0 && nArgs >= 2) {
        const char* found = strstr(args[0], args[1]);
        snprintf(tmp, sizeof(tmp), "%ld", found != NULL ? (long)(found - args[0]) : -1L);
        emitStr(tmp, out, outCap, outLen);
    } else if (strcmp(name, "substr") == 0 && nArgs >= 2) {
        const size_t slen = strlen(args[0]);
        const int start   = atoi(args[1]);
        const int maxLen  = nArgs >= 3 ? atoi(args[2]) : (int)slen;
        if (start >= 0 && (size_t)start < slen && maxLen > 0) {
            size_t avail = slen - (size_t)start;
            if ((size_t)maxLen < avail)
                avail = (size_t)maxLen;
            if (avail >= sizeof(tmp))
                avail = sizeof(tmp) - 1U;
            memcpy(tmp, args[0] + start, avail);
            tmp[avail] = '\0';
            emitStr(tmp, out, outCap, outLen);
        }
    } else if (strcmp(name, "translit") == 0 && nArgs >= 2) {
        const char* from = args[1];
        const char* to   = nArgs >= 3 ? args[2] : "";
        const size_t fl  = strlen(from);
        const size_t tl  = strlen(to);
        size_t w         = 0U;
        for (size_t i = 0U; args[0][i] != '\0' && w + 1U < sizeof(tmp); ++i) {
            const char c = args[0][i];
            int hit      = 0;
            for (size_t j = 0U; j < fl; ++j) {
                if (from[j] == c) {
                    hit = 1;
                    if (j < tl)
                        tmp[w++] = to[j];
                    break;
                }
            }
            if (!hit)
                tmp[w++] = c;
        }
        tmp[w] = '\0';
        emitStr(tmp, out, outCap, outLen);
    } else if (strcmp(name, "shift") == 0) {
        for (int i = 1; i < nArgs; ++i) {
            if (i > 1)
                emitStr(",", out, outCap, outLen);
            emitStr(args[i], out, outCap, outLen);
        }
    } else if (strcmp(name, "dnl") == 0) {
        const char* p = *pCursor;
        while (*p != '\0' && *p != '\n')
            ++p;
        if (*p == '\n')
            ++p;
        *pCursor = p;
    } else if (strcmp(name, "changequote") == 0) {
        strncpy(g_quoteL, nArgs >= 1 ? args[0] : "`", sizeof(g_quoteL) - 1U);
        strncpy(g_quoteR, nArgs >= 2 ? args[1] : (nArgs == 1 ? "" : "'"), sizeof(g_quoteR) - 1U);
    } else if (strcmp(name, "changecom") == 0) {
        strncpy(g_comL, nArgs >= 1 ? args[0] : "", sizeof(g_comL) - 1U);
        strncpy(g_comR, nArgs >= 2 ? args[1] : "\n", sizeof(g_comR) - 1U);
    } else if (strcmp(name, "divert") == 0) {
        g_curDiv = nArgs >= 1 ? atoi(args[0]) : 0;
    } else if (strcmp(name, "undivert") == 0) {
        if (nArgs == 0) {
            for (int d = 1; d < MAX_DIVERSIONS; ++d) {
                if (g_divLen[d] > 0U) {
                    const int saved = g_curDiv;
                    g_curDiv        = 0;
                    emitStr(g_divBuf[d], out, outCap, outLen);
                    g_curDiv       = saved;
                    g_divLen[d]    = 0U;
                    g_divBuf[d][0] = '\0';
                }
            }
        } else {
            for (int i = 0; i < nArgs; ++i) {
                const int d = atoi(args[i]);
                if (d > 0 && d < MAX_DIVERSIONS && g_divLen[d] > 0U) {
                    const int saved = g_curDiv;
                    g_curDiv        = 0;
                    emitStr(g_divBuf[d], out, outCap, outLen);
                    g_curDiv       = saved;
                    g_divLen[d]    = 0U;
                    g_divBuf[d][0] = '\0';
                }
            }
        }
    } else if (strcmp(name, "m4wrap") == 0 && nArgs >= 1) {
        const size_t cur = strlen(g_wrap);
        strncat(g_wrap, args[0], sizeof(g_wrap) - cur - 1U);
    } else if ((strcmp(name, "include") == 0 || strcmp(name, "sinclude") == 0) && nArgs >= 1) {
        FILE* f = fopen(args[0], "r");
        if (f == NULL) {
            if (strcmp(name, "include") == 0)
                fprintf(stderr, "m4: cannot open %s\n", args[0]);
            return;
        }
        char ibuf[4096];
        const size_t got = fread(ibuf, 1U, sizeof(ibuf) - 1U, f);
        ibuf[got]        = '\0';
        (void)fclose(f);
        processText(ibuf, out, outCap, outLen, depth + 1);
    } else {
        Macro* m = findMacro(name);
        if (m == NULL)
            return;
        char exp[MAX_VAL];
        size_t w = 0U;
        for (const char* s = m->val; *s != '\0' && w + 1U < sizeof(exp); ++s) {
            if (*s == '$' && s[1] != '\0') {
                ++s;
                const size_t rem = sizeof(exp) - w;
                if (*s == '#') {
                    char numBuf[32];
                    (void)snprintf(numBuf, sizeof(numBuf), "%d", nArgs);
                    for (const char* p = numBuf; *p != '\0' && w + 1U < sizeof(exp); ++p)
                        exp[w++] = *p;
                } else if (*s == '0') {
                    for (const char* p = name; *p != '\0' && w + 1U < sizeof(exp); ++p)
                        exp[w++] = *p;
                } else if (*s >= '1' && *s <= '9') {
                    const int idx = *s - '1';
                    if (idx < nArgs) {
                        for (const char* p = args[idx]; *p != '\0' && w + 1U < sizeof(exp); ++p)
                            exp[w++] = *p;
                    }
                } else if (*s == '*' || *s == '@') {
                    for (int k = 0; k < nArgs && w + 1U < sizeof(exp); ++k) {
                        if (k > 0 && w + 1U < sizeof(exp))
                            exp[w++] = ',';
                        for (const char* p = args[k]; *p != '\0' && w + 1U < sizeof(exp); ++p)
                            exp[w++] = *p;
                    }
                } else if (rem > 2U) {
                    exp[w++] = '$';
                    exp[w++] = *s;
                } else if (rem > 1U) {
                    exp[w++] = '$';
                }
            } else {
                exp[w++] = *s;
            }
        }
        exp[w] = '\0';
        processText(exp, out, outCap, outLen, depth + 1);
    }
}

static int isBuiltin(const char* name)
{
    static const char* const kBuiltins[] = { "define", "undefine", "ifdef", "ifelse", "include", "sinclude", "divert",
        "undivert", "eval", "dnl", "changequote", "changecom", "decr", "incr", "index", "len", "shift", "substr",
        "translit", "m4wrap", NULL };
    for (int i = 0; kBuiltins[i] != NULL; ++i) {
        if (strcmp(name, kBuiltins[i]) == 0)
            return 1;
    }
    return 0;
}

static void processText(const char* src, char* out, size_t outCap, size_t* outLen, int depth)
{
    if (depth > 16 || src == NULL)
        return;
    const size_t ql = strlen(g_quoteL);
    const size_t qr = strlen(g_quoteR);
    const size_t cl = strlen(g_comL);
    const size_t cr = strlen(g_comR);
    size_t i        = 0U;

    while (src[i] != '\0') {
        if (ql > 0U && strncmp(src + i, g_quoteL, ql) == 0) {
            i += ql;
            int qDepth = 1;
            while (src[i] != '\0' && qDepth > 0) {
                if (strncmp(src + i, g_quoteL, ql) == 0) {
                    ++qDepth;
                    char tmp[16];
                    memcpy(tmp, g_quoteL, ql);
                    tmp[ql] = '\0';
                    emitStr(tmp, out, outCap, outLen);
                    i += ql;
                } else if (qr > 0U && strncmp(src + i, g_quoteR, qr) == 0) {
                    --qDepth;
                    if (qDepth > 0) {
                        char tmp[16];
                        memcpy(tmp, g_quoteR, qr);
                        tmp[qr] = '\0';
                        emitStr(tmp, out, outCap, outLen);
                    }
                    i += qr;
                } else {
                    char ch[2] = { src[i++], '\0' };
                    emitStr(ch, out, outCap, outLen);
                }
            }
            continue;
        }
        if (cl > 0U && strncmp(src + i, g_comL, cl) == 0) {
            while (src[i] != '\0' && !(cr > 0U && strncmp(src + i, g_comR, cr) == 0)) {
                char ch[2] = { src[i++], '\0' };
                emitStr(ch, out, outCap, outLen);
            }
            if (cr > 0U && strncmp(src + i, g_comR, cr) == 0) {
                emitStr(g_comR, out, outCap, outLen);
                i += cr;
            }
            continue;
        }
        if (isIdentStart(src[i])) {
            char name[MAX_NAME];
            size_t n = 0U;
            while (isIdentChar(src[i]) && n + 1U < MAX_NAME)
                name[n++] = src[i++];
            name[n] = '\0';
            if (isBuiltin(name) || findMacro(name) != NULL) {
                char args[MAX_ARGS][MAX_VAL];
                int nArgs = 0;
                if (src[i] == '(')
                    i = collectArgs(src, i, args, &nArgs, depth + 1);
                const char* cursor = src + i;
                expandBuiltinOrMacro(name, args, nArgs, out, outCap, outLen, depth, &cursor);
                i = (size_t)(cursor - src);
            } else {
                emitStr(name, out, outCap, outLen);
            }
            continue;
        }
        char ch[2] = { src[i++], '\0' };
        emitStr(ch, out, outCap, outLen);
    }
}

int main(int argc, char** argv)
{
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (strncmp(argv[i], "-D", 2U) == 0) {
            const char* def = argv[i][2] != '\0' ? argv[i] + 2 : (i + 1 < argc ? argv[++i] : "");
            const char* eq  = strchr(def, '=');
            if (eq != NULL) {
                char name[MAX_NAME];
                const size_t nl = (size_t)(eq - def) < MAX_NAME - 1U ? (size_t)(eq - def) : MAX_NAME - 1U;
                memcpy(name, def, nl);
                name[nl] = '\0';
                defineMacro(name, eq + 1);
            } else {
                defineMacro(def, "");
            }
        } else if (strncmp(argv[i], "-U", 2U) == 0) {
            const char* name = argv[i][2] != '\0' ? argv[i] + 2 : (i + 1 < argc ? argv[++i] : "");
            undefMacro(name);
        } else if (strcmp(argv[i], "-s") == 0) {
            g_syncLines = 1;
        } else {
            fprintf(stderr, "usage: m4 [-s] [-D name[=val]] [-U name] [file ...]\n");
            return 1;
        }
        ++i;
    }
    (void)g_syncLines;

    static char inBuf[MAX_OUT];
    static char outBuf[MAX_OUT];
    size_t inLen  = 0U;
    size_t outLen = 0U;
    outBuf[0]     = '\0';

    if (i >= argc) {
        inLen        = fread(inBuf, 1U, sizeof(inBuf) - 1U, stdin);
        inBuf[inLen] = '\0';
        processText(inBuf, outBuf, sizeof(outBuf), &outLen, 0);
    } else {
        for (; i < argc; ++i) {
            FILE* f = strcmp(argv[i], "-") == 0 ? stdin : fopen(argv[i], "r");
            if (f == NULL) {
                fprintf(stderr, "m4: cannot open %s\n", argv[i]);
                return 1;
            }
            inLen        = fread(inBuf, 1U, sizeof(inBuf) - 1U, f);
            inBuf[inLen] = '\0';
            if (f != stdin)
                (void)fclose(f);
            processText(inBuf, outBuf, sizeof(outBuf), &outLen, 0);
        }
    }

    if (g_wrap[0] != '\0')
        processText(g_wrap, outBuf, sizeof(outBuf), &outLen, 0);
    for (int d = 1; d < MAX_DIVERSIONS; ++d) {
        if (g_divLen[d] > 0U) {
            g_curDiv = 0;
            emitStr(g_divBuf[d], outBuf, sizeof(outBuf), &outLen);
        }
    }
    fputs(outBuf, stdout);
    return 0;
}
