/* Sovereign POSIX.1-2024 awk and bc programmable utilities. */
#include "xcu.h"

#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char* s;
    size_t pos;
    int err;
    int depth;
} BcState;

static void bc_skip(BcState* st)
{
    while (st->s[st->pos] == ' ' || st->s[st->pos] == '\t')
        ++st->pos;
}

static long long bc_parse_cmp(BcState* st);

static long long bc_parse_primary(BcState* st)
{
    if (st->depth >= 64) {
        st->err = 1;
        return 0;
    }
    ++st->depth;
    bc_skip(st);
    if (st->s[st->pos] == '-') {
        ++st->pos;
        const unsigned long long neg = 0ULL - (unsigned long long)bc_parse_primary(st);
        --st->depth;
        return (long long)neg;
    }
    if (st->s[st->pos] == '(') {
        ++st->pos;
        long long v = bc_parse_cmp(st);
        bc_skip(st);
        if (st->s[st->pos] != ')') {
            st->err = 1;
            --st->depth;
            return 0;
        }
        ++st->pos;
        --st->depth;
        return v;
    }
    if (!isdigit((unsigned char)st->s[st->pos])) {
        st->err = 1;
        --st->depth;
        return 0;
    }
    unsigned long long v = 0ULL;
    while (isdigit((unsigned char)st->s[st->pos])) {
        v = v * 10ULL + (unsigned long long)(st->s[st->pos++] - '0');
    }
    --st->depth;
    return (long long)v;
}

static long long bc_parse_pow(BcState* st)
{
    long long base = bc_parse_primary(st);
    bc_skip(st);
    if (st->s[st->pos] == '^') {
        ++st->pos;
        long long exp = bc_parse_primary(st);
        if (exp < 0 || exp > 30) {
            st->err = 1;
            return 0;
        }
        unsigned long long r = 1ULL;
        for (long long k = 0; k < exp; ++k)
            r *= (unsigned long long)base;
        return (long long)r;
    }
    return base;
}

static long long bc_parse_mul(BcState* st)
{
    long long left = bc_parse_pow(st);
    while (!st->err) {
        bc_skip(st);
        char op = st->s[st->pos];
        if (op != '*' && op != '/' && op != '%')
            break;
        ++st->pos;
        long long right = bc_parse_pow(st);
        if (op == '*')
            left = (long long)((unsigned long long)left * (unsigned long long)right);
        else if (right == 0 || (left == LLONG_MIN && right == -1)) {
            st->err = 1;
            return 0;
        } else if (op == '/')
            left /= right;
        else
            left %= right;
    }
    return left;
}

static long long bc_parse_add(BcState* st)
{
    long long left = bc_parse_mul(st);
    while (!st->err) {
        bc_skip(st);
        char op = st->s[st->pos];
        if (op != '+' && op != '-')
            break;
        ++st->pos;
        long long right = bc_parse_mul(st);
        if (op == '+')
            left = (long long)((unsigned long long)left + (unsigned long long)right);
        else
            left = (long long)((unsigned long long)left - (unsigned long long)right);
    }
    return left;
}

static long long bc_parse_cmp(BcState* st)
{
    long long left = bc_parse_add(st);
    bc_skip(st);
    if (strncmp(st->s + st->pos, "==", 2U) == 0) {
        st->pos += 2U;
        return left == bc_parse_add(st);
    }
    if (strncmp(st->s + st->pos, "!=", 2U) == 0) {
        st->pos += 2U;
        return left != bc_parse_add(st);
    }
    if (strncmp(st->s + st->pos, "<=", 2U) == 0) {
        st->pos += 2U;
        return left <= bc_parse_add(st);
    }
    if (strncmp(st->s + st->pos, ">=", 2U) == 0) {
        st->pos += 2U;
        return left >= bc_parse_add(st);
    }
    if (st->s[st->pos] == '<') {
        ++st->pos;
        return left < bc_parse_add(st);
    }
    if (st->s[st->pos] == '>') {
        ++st->pos;
        return left > bc_parse_add(st);
    }
    return left;
}

int xcu_bc(int argc, char** argv)
{
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "-l") == 0) {
            ++i;
            continue;
        }
        break;
    }
    char line[1024];
    int first = 1;
    while (first || i < argc) {
        first   = 0;
        FILE* f = (i >= argc || strcmp(argv[i], "-") == 0) ? stdin : fopen(argv[i], "r");
        if (f == NULL)
            return 1;
        while (fgets(line, (int)sizeof(line), f) != NULL) {
            char* nl = strchr(line, '\n');
            if (nl != NULL)
                *nl = '\0';
            if (line[0] == '\0' || strcmp(line, "quit") == 0) {
                if (strcmp(line, "quit") == 0)
                    break;
                continue;
            }
            BcState st;
            st.s          = line;
            st.pos        = 0U;
            st.err        = 0;
            st.depth      = 0;
            long long val = bc_parse_cmp(&st);
            bc_skip(&st);
            if (st.err || st.s[st.pos] != '\0') {
                fprintf(stderr, "bc: syntax error\n");
                if (f != stdin)
                    (void)fclose(f);
                return 1;
            }
            printf("%lld\n", val);
        }
        if (f != stdin)
            (void)fclose(f);
        ++i;
    }
    return 0;
}

static size_t awk_split_fields(char* line, char fs, int wsMode, char* fields[], size_t maxF)
{
    size_t n = 0U;
    char* p  = line;
    if (wsMode) {
        while (*p != '\0' && n < maxF) {
            while (*p == ' ' || *p == '\t')
                ++p;
            if (*p == '\0')
                break;
            fields[n++] = p;
            while (*p != '\0' && *p != ' ' && *p != '\t')
                ++p;
            if (*p != '\0')
                *p++ = '\0';
        }
        return n;
    }
    if (*p == '\0')
        return 0U;
    while (n < maxF) {
        fields[n++] = p;
        char* sep   = strchr(p, fs);
        if (sep == NULL)
            break;
        *sep = '\0';
        p    = sep + 1;
    }
    return n;
}

static void awk_exec_print(
    const char* expr, const char* fullLine, char* fields[], size_t nf, unsigned long nr, const char* ofs)
{
    const char* p = expr;
    while (*p == ' ' || *p == '\t')
        ++p;
    if (*p == '\0' || *p == '}') {
        puts(fullLine);
        return;
    }
    int first = 1;
    while (*p != '\0' && *p != '}') {
        while (*p == ' ' || *p == '\t')
            ++p;
        if (!first)
            fputs(ofs, stdout);
        first = 0;
        if (*p == '"') {
            ++p;
            while (*p != '\0' && *p != '"')
                putchar(*p++);
            if (*p == '"')
                ++p;
        } else if (*p == '$') {
            ++p;
            long idx = strtol(p, (char**)&p, 10);
            if (idx == 0)
                fputs(fullLine, stdout);
            else if (idx > 0 && (size_t)idx <= nf)
                fputs(fields[idx - 1], stdout);
        } else if (strncmp(p, "NR", 2U) == 0 && !isalnum((unsigned char)p[2])) {
            printf("%lu", nr);
            p += 2;
        } else if (strncmp(p, "NF", 2U) == 0 && !isalnum((unsigned char)p[2])) {
            printf("%zu", nf);
            p += 2;
        } else {
            while (*p != '\0' && *p != ',' && *p != '}' && *p != ' ' && *p != '\t')
                putchar(*p++);
        }
        while (*p == ' ' || *p == '\t')
            ++p;
        if (*p == ',')
            ++p;
        else
            break;
    }
    putchar('\n');
}

int xcu_awk(int argc, char** argv)
{
    char fs    = ' ';
    int wsMode = 1;
    int i      = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (argv[i][1] == 'F') {
            const char* s = argv[i][2] != '\0' ? argv[i] + 2 : ((i + 1 < argc) ? argv[++i] : " ");
            fs            = s[0] != '\0' ? s[0] : ' ';
            wsMode        = 0;
        } else if (strcmp(argv[i], "-v") == 0 && i + 1 < argc) {
            ++i;
        } else {
            break;
        }
        ++i;
    }
    if (i >= argc) {
        fprintf(stderr, "usage: awk [-F sep] 'program' [file ...]\n");
        return 1;
    }
    const char* prog   = argv[i++];
    const char* brace  = strchr(prog, '{');
    const char* action = brace != NULL ? brace + 1 : "";
    while (*action == ' ' || *action == '\t')
        ++action;
    if (strncmp(prog, "BEGIN", 5U) == 0 && brace != NULL) {
        if (strncmp(action, "print", 5U) == 0)
            awk_exec_print(action + 5, "", NULL, 0U, 0UL, " ");
        return 0;
    }
    int isPrint           = (strncmp(action, "print", 5U) == 0);
    const char* printExpr = isPrint ? action + 5 : "";
    char orig[4096];
    char work[4096];
    char* fields[128];
    unsigned long nr = 0UL;
    int first        = 1;
    while (first || i < argc) {
        first   = 0;
        FILE* f = (i >= argc || strcmp(argv[i], "-") == 0) ? stdin : fopen(argv[i], "r");
        if (f == NULL)
            return 1;
        while (fgets(orig, (int)sizeof(orig), f) != NULL) {
            ++nr;
            size_t len = strlen(orig);
            if (len > 0U && orig[len - 1U] == '\n')
                orig[--len] = '\0';
            memcpy(work, orig, len + 1U);
            size_t nf = awk_split_fields(work, fs, wsMode, fields, 128U);
            if (isPrint)
                awk_exec_print(printExpr, orig, fields, nf, nr, " ");
            else if (brace == NULL)
                puts(orig);
        }
        if (f != stdin)
            (void)fclose(f);
        ++i;
    }
    return 0;
}
