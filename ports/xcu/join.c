/* First-party POSIX.1-2024 join utility. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_FIELDS 64
#define MAX_LINE 2048
#define MAX_OUT 64

typedef struct {
    int file;
    size_t field;
} OutSpec;

static size_t splitLine(char* line, char delim, int useDelim, const char* fields[MAX_FIELDS])
{
    size_t count = 0U;
    char* p      = line;
    if (!useDelim) {
        while (*p != '\0' && count < MAX_FIELDS) {
            while (*p == ' ' || *p == '\t')
                ++p;
            if (*p == '\0')
                break;
            fields[count++] = p;
            while (*p != '\0' && *p != ' ' && *p != '\t')
                ++p;
            if (*p != '\0')
                *p++ = '\0';
        }
    } else {
        while (count < MAX_FIELDS) {
            fields[count++] = p;
            char* sep       = strchr(p, delim);
            if (sep == NULL)
                break;
            *sep = '\0';
            p    = sep + 1;
        }
    }
    return count;
}

static void emitLine(const char* f1[MAX_FIELDS], size_t n1, const char* f2[MAX_FIELDS], size_t n2, size_t k1, size_t k2,
    const OutSpec* outs, size_t nOut, const char* emptyStr, char sep, int matched)
{
    if (nOut > 0U) {
        const char* key = (matched || k1 < n1) ? (k1 < n1 ? f1[k1] : emptyStr) : (k2 < n2 ? f2[k2] : emptyStr);
        for (size_t i = 0U; i < nOut; ++i) {
            if (i > 0U)
                putchar(sep);
            const char* val = emptyStr;
            if (outs[i].file == 0)
                val = key;
            else if (outs[i].file == 1 && outs[i].field > 0U && outs[i].field - 1U < n1)
                val = f1[outs[i].field - 1U];
            else if (outs[i].file == 2 && outs[i].field > 0U && outs[i].field - 1U < n2)
                val = f2[outs[i].field - 1U];
            fputs(val, stdout);
        }
        putchar('\n');
        return;
    }

    int first       = 1;
    const char* key = (k1 < n1) ? f1[k1] : ((k2 < n2) ? f2[k2] : emptyStr);
    fputs(key, stdout);
    first = 0;
    for (size_t i = 0U; i < n1; ++i) {
        if (i == k1)
            continue;
        if (!first)
            putchar(sep);
        fputs(f1[i], stdout);
        first = 0;
    }
    for (size_t i = 0U; i < n2; ++i) {
        if (i == k2)
            continue;
        if (!first)
            putchar(sep);
        fputs(f2[i], stdout);
        first = 0;
    }
    putchar('\n');
}

static int readNextLine(FILE* f, char* buf, size_t cap)
{
    if (fgets(buf, (int)cap, f) == NULL)
        return 0;
    size_t len = strlen(buf);
    while (len > 0U && (buf[len - 1U] == '\n' || buf[len - 1U] == '\r'))
        buf[--len] = '\0';
    return 1;
}

int main(int argc, char** argv)
{
    int printUnpair1     = 0;
    int printUnpair2     = 0;
    int onlyUnpair1      = 0;
    int onlyUnpair2      = 0;
    const char* emptyStr = "";
    char delim           = ' ';
    int useDelim         = 0;
    size_t field1        = 1U;
    size_t field2        = 1U;
    OutSpec outs[MAX_OUT];
    size_t nOut = 0U;
    int i       = 1;

    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (strcmp(argv[i], "-a") == 0 && i + 1 < argc) {
            const int w = atoi(argv[++i]);
            if (w == 1)
                printUnpair1 = 1;
            else if (w == 2)
                printUnpair2 = 1;
        } else if (strcmp(argv[i], "-v") == 0 && i + 1 < argc) {
            const int w = atoi(argv[++i]);
            if (w == 1)
                onlyUnpair1 = 1;
            else if (w == 2)
                onlyUnpair2 = 1;
        } else if (strcmp(argv[i], "-e") == 0 && i + 1 < argc) {
            emptyStr = argv[++i];
        } else if (strcmp(argv[i], "-t") == 0 && i + 1 < argc) {
            delim    = argv[++i][0];
            useDelim = 1;
        } else if (strcmp(argv[i], "-1") == 0 && i + 1 < argc) {
            field1 = (size_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "-2") == 0 && i + 1 < argc) {
            field2 = (size_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            char list[256];
            strncpy(list, argv[++i], sizeof(list) - 1U);
            list[sizeof(list) - 1U] = '\0';
            char* p                 = list;
            while (*p != '\0' && nOut < MAX_OUT) {
                while (*p == ' ' || *p == '\t' || *p == ',')
                    ++p;
                if (*p == '\0')
                    break;
                char* tok = p;
                while (*p != '\0' && *p != ' ' && *p != '\t' && *p != ',')
                    ++p;
                if (*p != '\0')
                    *p++ = '\0';
                if (strcmp(tok, "0") == 0) {
                    outs[nOut].file  = 0;
                    outs[nOut].field = 0U;
                    ++nOut;
                } else if ((tok[0] == '1' || tok[0] == '2') && tok[1] == '.') {
                    outs[nOut].file  = tok[0] - '0';
                    outs[nOut].field = (size_t)strtoul(tok + 2, NULL, 10);
                    ++nOut;
                }
            }
        } else {
            fprintf(stderr, "usage: join [-a 1|2] [-e str] [-o list] [-t char] [-v 1|2] [-1 f] [-2 f] file1 file2\n");
            return 1;
        }
        ++i;
    }

    if (argc - i != 2 || field1 == 0U || field2 == 0U) {
        fprintf(stderr, "usage: join [-a 1|2] [-e str] [-o list] [-t char] [-v 1|2] [-1 f] [-2 f] file1 file2\n");
        return 1;
    }

    FILE* fp1 = strcmp(argv[i], "-") == 0 ? stdin : fopen(argv[i], "r");
    FILE* fp2 = strcmp(argv[i + 1], "-") == 0 ? stdin : fopen(argv[i + 1], "r");
    if (fp1 == NULL || fp2 == NULL) {
        fprintf(stderr, "join: cannot open input file\n");
        if (fp1 != NULL && fp1 != stdin)
            (void)fclose(fp1);
        if (fp2 != NULL && fp2 != stdin)
            (void)fclose(fp2);
        return 1;
    }

    char raw1[MAX_LINE];
    char raw2[MAX_LINE];
    char buf1[MAX_LINE];
    char buf2[MAX_LINE];
    const char* f1[MAX_FIELDS];
    const char* f2[MAX_FIELDS];
    size_t n1 = 0U;
    size_t n2 = 0U;
    int has1  = readNextLine(fp1, raw1, sizeof(raw1));
    int has2  = readNextLine(fp2, raw2, sizeof(raw2));
    if (has1) {
        (void)snprintf(buf1, sizeof(buf1), "%s", raw1);
        n1 = splitLine(buf1, delim, useDelim, f1);
    }
    if (has2) {
        (void)snprintf(buf2, sizeof(buf2), "%s", raw2);
        n2 = splitLine(buf2, delim, useDelim, f2);
    }

    const int suppressPairs = (onlyUnpair1 || onlyUnpair2);
    const char sep          = useDelim ? delim : ' ';

    while (has1 && has2) {
        const char* k1 = (field1 - 1U < n1) ? f1[field1 - 1U] : "";
        const char* k2 = (field2 - 1U < n2) ? f2[field2 - 1U] : "";
        const int cmp  = strcmp(k1, k2);
        if (cmp == 0) {
            if (!suppressPairs)
                emitLine(f1, n1, f2, n2, field1 - 1U, field2 - 1U, outs, nOut, emptyStr, sep, 1);
            has1 = readNextLine(fp1, raw1, sizeof(raw1));
            if (has1) {
                (void)snprintf(buf1, sizeof(buf1), "%s", raw1);
                n1 = splitLine(buf1, delim, useDelim, f1);
            }
            has2 = readNextLine(fp2, raw2, sizeof(raw2));
            if (has2) {
                (void)snprintf(buf2, sizeof(buf2), "%s", raw2);
                n2 = splitLine(buf2, delim, useDelim, f2);
            }
        } else if (cmp < 0) {
            if (printUnpair1 || onlyUnpair1)
                emitLine(f1, n1, NULL, 0U, field1 - 1U, 0U, outs, nOut, emptyStr, sep, 0);
            has1 = readNextLine(fp1, raw1, sizeof(raw1));
            if (has1) {
                (void)snprintf(buf1, sizeof(buf1), "%s", raw1);
                n1 = splitLine(buf1, delim, useDelim, f1);
            }
        } else {
            if (printUnpair2 || onlyUnpair2)
                emitLine(NULL, 0U, f2, n2, 0U, field2 - 1U, outs, nOut, emptyStr, sep, 0);
            has2 = readNextLine(fp2, raw2, sizeof(raw2));
            if (has2) {
                (void)snprintf(buf2, sizeof(buf2), "%s", raw2);
                n2 = splitLine(buf2, delim, useDelim, f2);
            }
        }
    }
    while (has1) {
        if (printUnpair1 || onlyUnpair1)
            emitLine(f1, n1, NULL, 0U, field1 - 1U, 0U, outs, nOut, emptyStr, sep, 0);
        has1 = readNextLine(fp1, raw1, sizeof(raw1));
        if (has1) {
            (void)snprintf(buf1, sizeof(buf1), "%s", raw1);
            n1 = splitLine(buf1, delim, useDelim, f1);
        }
    }
    while (has2) {
        if (printUnpair2 || onlyUnpair2)
            emitLine(NULL, 0U, f2, n2, 0U, field2 - 1U, outs, nOut, emptyStr, sep, 0);
        has2 = readNextLine(fp2, raw2, sizeof(raw2));
        if (has2) {
            (void)snprintf(buf2, sizeof(buf2), "%s", raw2);
            n2 = splitLine(buf2, delim, useDelim, f2);
        }
    }

    if (fp1 != stdin)
        (void)fclose(fp1);
    if (fp2 != stdin)
        (void)fclose(fp2);
    return 0;
}
