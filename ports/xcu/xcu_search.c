/* Sovereign POSIX.1-2024 base search, diff, patch, and edit utilities. */
#include "xcu.h"

#include <ctype.h>
#include <errno.h>
#include <regex.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char** srch_read_lines(const char* path, size_t* outCount)
{
    *outCount = 0U;
    FILE* f = strcmp(path, "-") == 0 ? stdin : fopen(path, "r");
    if (f == NULL)
        return NULL;
    size_t cap = 32U;
    size_t n = 0U;
    char** arr = (char**)malloc(cap * sizeof(char*));
    if (arr == NULL) {
        if (f != stdin)
            (void)fclose(f);
        return NULL;
    }
    char buf[4096];
    while (fgets(buf, (int)sizeof(buf), f) != NULL) {
        if (n == cap) {
            cap *= 2U;
            char** next = (char**)realloc(arr, cap * sizeof(char*));
            if (next == NULL)
                break;
            arr = next;
        }
        arr[n++] = strdup(buf);
    }
    if (f != stdin)
        (void)fclose(f);
    *outCount = n;
    return arr;
}

static void srch_free_lines(char** arr, size_t n)
{
    if (arr == NULL)
        return;
    for (size_t i = 0U; i < n; ++i)
        free(arr[i]);
    free(arr);
}

int xcu_diff(int argc, char** argv)
{
    int unified = 0;
    int ignoreCase = 0;
    int quiet = 0;
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (strcmp(argv[i], "-u") == 0)
            unified = 1;
        else if (strcmp(argv[i], "-U") == 0 && i + 1 < argc) {
            unified = 1;
            ++i;
        } else if (strcmp(argv[i], "-i") == 0)
            ignoreCase = 1;
        else if (strcmp(argv[i], "-q") == 0)
            quiet = 1;
        else if (strcmp(argv[i], "-b") == 0 || strcmp(argv[i], "-c") == 0)
            continue;
        else {
            fprintf(stderr, "usage: diff [-uiqb] file1 file2\n");
            return 2;
        }
        ++i;
    }
    if (argc - i != 2) {
        fprintf(stderr, "usage: diff [-uiqb] file1 file2\n");
        return 2;
    }
    size_t n1 = 0U, n2 = 0U;
    char** l1 = srch_read_lines(argv[i], &n1);
    char** l2 = srch_read_lines(argv[i + 1], &n2);
    if (l1 == NULL || l2 == NULL) {
        srch_free_lines(l1, n1);
        srch_free_lines(l2, n2);
        return 2;
    }
    size_t maxN = n1 > n2 ? n1 : n2;
    int differ = 0;
    for (size_t k = 0U; k < maxN; ++k) {
        const char* a = (k < n1) ? l1[k] : NULL;
        const char* b = (k < n2) ? l2[k] : NULL;
        int eq = 0;
        if (a != NULL && b != NULL)
            eq = (ignoreCase ? strcasecmp(a, b) : strcmp(a, b)) == 0;
        if (!eq) {
            differ = 1;
            break;
        }
    }
    if (differ && !quiet) {
        if (unified) {
            printf("--- %s\n+++ %s\n@@ -1,%zu +1,%zu @@\n", argv[i], argv[i + 1], n1, n2);
            for (size_t k = 0U; k < maxN; ++k) {
                const char* a = (k < n1) ? l1[k] : NULL;
                const char* b = (k < n2) ? l2[k] : NULL;
                int eq = (a != NULL && b != NULL)
                    && (ignoreCase ? strcasecmp(a, b) : strcmp(a, b)) == 0;
                if (eq) {
                    printf(" %s", a);
                } else {
                    if (a != NULL)
                        printf("-%s", a);
                    if (b != NULL)
                        printf("+%s", b);
                }
            }
        } else {
            for (size_t k = 0U; k < maxN; ++k) {
                const char* a = (k < n1) ? l1[k] : NULL;
                const char* b = (k < n2) ? l2[k] : NULL;
                int eq = (a != NULL && b != NULL)
                    && (ignoreCase ? strcasecmp(a, b) : strcmp(a, b)) == 0;
                if (!eq) {
                    printf("%zuc%zu\n", k + 1U, k + 1U);
                    if (a != NULL)
                        printf("< %s", a);
                    if (a != NULL && b != NULL)
                        puts("---");
                    if (b != NULL)
                        printf("> %s", b);
                }
            }
        }
    }
    srch_free_lines(l1, n1);
    srch_free_lines(l2, n2);
    return differ;
}

int xcu_ed(int argc, char** argv)
{
    int silent = 0;
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "-s") == 0)
            silent = 1;
        else if (strcmp(argv[i], "-p") == 0 && i + 1 < argc)
            ++i;
        ++i;
    }
    const char* file = (i < argc) ? argv[i] : NULL;
    char* lines[512];
    size_t count = 0U;
    if (file != NULL) {
        FILE* f = fopen(file, "r");
        if (f != NULL) {
            char b[1024];
            size_t bytes = 0U;
            while (count < 512U && fgets(b, (int)sizeof(b), f) != NULL) {
                bytes += strlen(b);
                lines[count++] = strdup(b);
            }
            (void)fclose(f);
            if (!silent)
                printf("%zu\n", bytes);
        }
    }
    size_t cur = count;
    char cmd[1024];
    while (fgets(cmd, (int)sizeof(cmd), stdin) != NULL) {
        size_t len = strlen(cmd);
        if (len > 0U && cmd[len - 1U] == '\n')
            cmd[--len] = '\0';
        const char* p = cmd;
        long addr = -1;
        if (*p == '.') {
            addr = (long)cur;
            ++p;
        } else if (*p == '$') {
            addr = (long)count;
            ++p;
        } else if (isdigit((unsigned char)*p)) {
            addr = strtol(p, (char**)&p, 10);
        }
        char op = *p;
        if (op == 'q' || op == 'Q') {
            break;
        } else if (op == 'p' || op == 'n') {
            if (addr >= 1 && (size_t)addr <= count)
                cur = (size_t)addr;
            if (cur >= 1U && cur <= count) {
                if (op == 'n')
                    printf("%zu\t", cur);
                fputs(lines[cur - 1U], stdout);
            }
        } else if (op == '=') {
            printf("%zu\n", addr >= 0 ? (size_t)addr : count);
        } else if (op == 'd') {
            if (addr >= 1 && (size_t)addr <= count)
                cur = (size_t)addr;
            if (cur >= 1U && cur <= count) {
                free(lines[cur - 1U]);
                for (size_t k = cur - 1U; k + 1U < count; ++k)
                    lines[k] = lines[k + 1U];
                --count;
                if (cur > count)
                    cur = count;
            }
        } else if (op == 'a' || op == 'i') {
            size_t ins = (op == 'a') ? (addr >= 0 ? (size_t)addr : cur) : (addr >= 1 ? (size_t)(addr - 1) : (cur > 0U ? cur - 1U : 0U));
            if (ins > count)
                ins = count;
            char in[1024];
            while (fgets(in, (int)sizeof(in), stdin) != NULL) {
                if (strcmp(in, ".\n") == 0 || strcmp(in, ".") == 0)
                    break;
                if (count < 512U) {
                    for (size_t k = count; k > ins; --k)
                        lines[k] = lines[k - 1U];
                    lines[ins++] = strdup(in);
                    ++count;
                    cur = ins;
                }
            }
        } else if (op == 'w') {
            const char* target = file;
            if (p[1] == ' ' && p[2] != '\0')
                target = p + 2;
            if (target != NULL) {
                FILE* out = fopen(target, "w");
                if (out != NULL) {
                    size_t bytes = 0U;
                    for (size_t k = 0U; k < count; ++k) {
                        bytes += strlen(lines[k]);
                        fputs(lines[k], out);
                    }
                    (void)fclose(out);
                    if (!silent)
                        printf("%zu\n", bytes);
                }
            }
        }
    }
    for (size_t k = 0U; k < count; ++k)
        free(lines[k]);
    return 0;
}

static int srch_match_fixed(const char* line, const char* pat, int icase)
{
    size_t pl = strlen(pat);
    if (pl == 0U)
        return 1;
    for (const char* p = line; *p != '\0'; ++p) {
        if (icase) {
            if (strncasecmp(p, pat, pl) == 0)
                return 1;
        } else {
            if (strncmp(p, pat, pl) == 0)
                return 1;
        }
    }
    return 0;
}

int xcu_grep(int argc, char** argv)
{
    int extended = 0, fixed = 0, countOnly = 0, icase = 0;
    int listFiles = 0, lineNum = 0, quiet = 0, suppress = 0, invert = 0;
    const char* pat = NULL;
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (strcmp(argv[i], "-e") == 0 && i + 1 < argc) {
            pat = argv[++i];
        } else {
            for (const char* p = argv[i] + 1; *p != '\0'; ++p) {
                switch (*p) {
                case 'E':
                    extended = 1;
                    break;
                case 'F':
                    fixed = 1;
                    break;
                case 'c':
                    countOnly = 1;
                    break;
                case 'i':
                    icase = 1;
                    break;
                case 'l':
                    listFiles = 1;
                    break;
                case 'n':
                    lineNum = 1;
                    break;
                case 'q':
                    quiet = 1;
                    break;
                case 's':
                    suppress = 1;
                    break;
                case 'v':
                    invert = 1;
                    break;
                default:
                    break;
                }
            }
        }
        ++i;
    }
    if (pat == NULL) {
        if (i >= argc) {
            fprintf(stderr, "usage: grep [-EFcilnqsv] pattern [file ...]\n");
            return 2;
        }
        pat = argv[i++];
    }
    regex_t re;
    if (!fixed) {
        int cflags = REG_NOSUB | (extended ? REG_EXTENDED : 0) | (icase ? REG_ICASE : 0);
        if (regcomp(&re, pat, cflags) != 0) {
            if (!suppress)
                fprintf(stderr, "grep: invalid pattern '%s'\n", pat);
            return 2;
        }
    }
    int multi = (argc - i > 1);
    int foundAny = 0;
    int errAny = 0;
    int first = 1;
    char line[4096];
    while (first || i < argc) {
        first = 0;
        const char* name = (i < argc) ? argv[i] : NULL;
        FILE* f = (name == NULL || strcmp(name, "-") == 0) ? stdin : fopen(name, "r");
        if (f == NULL) {
            if (!suppress)
                fprintf(stderr, "grep: %s: %s\n", name, strerror(errno));
            errAny = 1;
            ++i;
            continue;
        }
        unsigned long lno = 0UL;
        unsigned long matches = 0UL;
        while (fgets(line, (int)sizeof(line), f) != NULL) {
            ++lno;
            size_t len = strlen(line);
            char saved = '\0';
            if (len > 0U && line[len - 1U] == '\n') {
                saved = '\n';
                line[len - 1U] = '\0';
            }
            int m = fixed ? srch_match_fixed(line, pat, icase) : (regexec(&re, line, 0U, NULL, 0) == 0);
            if (invert)
                m = !m;
            if (m) {
                ++matches;
                foundAny = 1;
                if (quiet) {
                    if (f != stdin)
                        (void)fclose(f);
                    if (!fixed)
                        regfree(&re);
                    return 0;
                }
                if (listFiles) {
                    if (name != NULL)
                        puts(name);
                    break;
                }
                if (!countOnly) {
                    if (multi && name != NULL)
                        printf("%s:", name);
                    if (lineNum)
                        printf("%lu:", lno);
                    fputs(line, stdout);
                    if (saved != '\0')
                        putchar('\n');
                    else
                        putchar('\n');
                }
            }
        }
        if (f != stdin)
            (void)fclose(f);
        if (countOnly && !quiet && !listFiles) {
            if (multi && name != NULL)
                printf("%s:", name);
            printf("%lu\n", matches);
        }
        ++i;
    }
    if (!fixed)
        regfree(&re);
    if (errAny && !foundAny)
        return 2;
    return foundAny ? 0 : 1;
}

int xcu_patch(int argc, char** argv)
{
    const char* patchPath = NULL;
    const char* outPath = NULL;
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "-i") == 0 && i + 1 < argc)
            patchPath = argv[++i];
        else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc)
            outPath = argv[++i];
        else if (strcmp(argv[i], "-p") == 0 && i + 1 < argc)
            ++i;
        else if (strcmp(argv[i], "-R") == 0 || strcmp(argv[i], "-N") == 0)
            continue;
        ++i;
    }
    const char* target = (i < argc) ? argv[i] : NULL;
    if (target == NULL) {
        fprintf(stderr, "usage: patch [-p num] [-i patchfile] [-o outfile] target\n");
        return 2;
    }
    size_t nLines = 0U;
    char** lines = srch_read_lines(target, &nLines);
    if (lines == NULL)
        return 1;
    FILE* pf = patchPath != NULL ? fopen(patchPath, "r") : stdin;
    if (pf == NULL) {
        srch_free_lines(lines, nLines);
        return 1;
    }
    char buf[1024];
    char* outLines[1024];
    size_t outN = 0U;
    size_t srcIdx = 0U;
    int inHunk = 0;
    while (fgets(buf, (int)sizeof(buf), pf) != NULL) {
        if (strncmp(buf, "--- ", 4U) == 0 || strncmp(buf, "+++ ", 4U) == 0)
            continue;
        if (strncmp(buf, "@@ ", 3U) == 0) {
            inHunk = 1;
            const char* minus = strchr(buf, '-');
            if (minus != NULL) {
                long start = strtol(minus + 1, NULL, 10);
                while (srcIdx < nLines && (long)(srcIdx + 1U) < start && outN < 1024U)
                    outLines[outN++] = strdup(lines[srcIdx++]);
            }
            continue;
        }
        if (!inHunk)
            continue;
        if (buf[0] == ' ') {
            if (outN < 1024U)
                outLines[outN++] = strdup(buf + 1);
            if (srcIdx < nLines)
                ++srcIdx;
        } else if (buf[0] == '-') {
            if (srcIdx < nLines)
                ++srcIdx;
        } else if (buf[0] == '+') {
            if (outN < 1024U)
                outLines[outN++] = strdup(buf + 1);
        }
    }
    if (pf != stdin)
        (void)fclose(pf);
    while (srcIdx < nLines && outN < 1024U)
        outLines[outN++] = strdup(lines[srcIdx++]);
    srch_free_lines(lines, nLines);
    const char* dest = outPath != NULL ? outPath : target;
    FILE* out = fopen(dest, "w");
    if (out == NULL) {
        for (size_t k = 0U; k < outN; ++k)
            free(outLines[k]);
        return 1;
    }
    for (size_t k = 0U; k < outN; ++k) {
        fputs(outLines[k], out);
        free(outLines[k]);
    }
    (void)fclose(out);
    return 0;
}

static void srch_sed_subst(const char* line, const char* pat, const char* repl, int global, char* out, size_t cap)
{
    size_t pl = strlen(pat);
    size_t rl = strlen(repl);
    size_t pos = 0U;
    int did = 0;
    const char* p = line;
    while (*p != '\0' && pos + 1U < cap) {
        if (pl > 0U && (!did || global) && strncmp(p, pat, pl) == 0) {
            size_t copy = rl < cap - 1U - pos ? rl : cap - 1U - pos;
            memcpy(out + pos, repl, copy);
            pos += copy;
            p += pl;
            did = 1;
        } else {
            out[pos++] = *p++;
        }
    }
    out[pos] = '\0';
}

int xcu_sed(int argc, char** argv)
{
    int quiet = 0;
    const char* script = NULL;
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (strcmp(argv[i], "-n") == 0)
            quiet = 1;
        else if (strcmp(argv[i], "-e") == 0 && i + 1 < argc)
            script = argv[++i];
        else if (strcmp(argv[i], "-E") == 0)
            continue;
        else
            break;
        ++i;
    }
    if (script == NULL) {
        if (i >= argc) {
            fprintf(stderr, "usage: sed [-nE] [-e script] [script] [file ...]\n");
            return 1;
        }
        script = argv[i++];
    }
    long sLine = 0, eLine = 0;
    int toEof = 0;
    const char* p = script;
    if (*p == '$') {
        toEof = 1;
        ++p;
    } else if (isdigit((unsigned char)*p)) {
        sLine = strtol(p, (char**)&p, 10);
        if (*p == ',') {
            ++p;
            if (*p == '$') {
                toEof = 1;
                ++p;
            } else {
                eLine = strtol(p, (char**)&p, 10);
            }
        }
    }
    char cmd = *p++;
    char pat[256] = { 0 };
    char repl[256] = { 0 };
    int global = 0;
    int printFlag = 0;
    if (cmd == 's' && *p != '\0') {
        char delim = *p++;
        size_t k = 0U;
        while (*p != '\0' && *p != delim && k + 1U < sizeof(pat))
            pat[k++] = *p++;
        pat[k] = '\0';
        if (*p == delim)
            ++p;
        k = 0U;
        while (*p != '\0' && *p != delim && k + 1U < sizeof(repl))
            repl[k++] = *p++;
        repl[k] = '\0';
        if (*p == delim)
            ++p;
        while (*p != '\0') {
            if (*p == 'g')
                global = 1;
            else if (*p == 'p')
                printFlag = 1;
            ++p;
        }
    }
    char line[4096];
    char out[4096];
    long lno = 0;
    int first = 1;
    while (first || i < argc) {
        first = 0;
        FILE* f = (i >= argc || strcmp(argv[i], "-") == 0) ? stdin : fopen(argv[i], "r");
        if (f == NULL)
            return 1;
        while (fgets(line, (int)sizeof(line), f) != NULL) {
            ++lno;
            size_t len = strlen(line);
            int hasNl = (len > 0U && line[len - 1U] == '\n');
            if (hasNl)
                line[--len] = '\0';
            int active = 1;
            if (sLine > 0 && eLine > 0)
                active = (lno >= sLine && lno <= eLine);
            else if (sLine > 0 && toEof)
                active = (lno >= sLine);
            else if (sLine > 0)
                active = (lno == sLine);
            if (cmd == 'd' && active)
                continue;
            if (cmd == '=' && active)
                printf("%ld\n", lno);
            if (cmd == 'p' && active) {
                fputs(line, stdout);
                if (hasNl)
                    putchar('\n');
            }
            if (cmd == 's' && active) {
                srch_sed_subst(line, pat, repl, global, out, sizeof(out));
                if (!quiet || (printFlag && strcmp(out, line) != 0)) {
                    fputs(out, stdout);
                    if (hasNl)
                        putchar('\n');
                }
            } else if (!quiet) {
                fputs(line, stdout);
                if (hasNl)
                    putchar('\n');
            }
            if (cmd == 'q' && active)
                break;
        }
        if (f != stdin)
            (void)fclose(f);
        ++i;
    }
    return 0;
}
