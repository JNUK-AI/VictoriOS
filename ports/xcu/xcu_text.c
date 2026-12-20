/* Sovereign POSIX.1-2024 base text filter and checksum utilities. */
#include "xcu.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t txt_crc_update(uint32_t crc, const uint8_t* data, size_t len)
{
    for (size_t i = 0U; i < len; ++i) {
        crc ^= ((uint32_t)data[i]) << 24U;
        for (int b = 0; b < 8; ++b) {
            if (crc & 0x80000000U)
                crc = (crc << 1U) ^ 0x04C11DB7U;
            else
                crc <<= 1U;
        }
    }
    return crc;
}

static uint32_t txt_crc_final(uint32_t crc, uint64_t total)
{
    uint8_t lb[8];
    size_t n = 0U;
    while (total > 0U && n < sizeof(lb)) {
        lb[n++] = (uint8_t)(total & 0xFFU);
        total >>= 8U;
    }
    if (n > 0U)
        crc = txt_crc_update(crc, lb, n);
    return ~crc;
}

int xcu_cksum(int argc, char** argv)
{
    int i = 1;
    if (i < argc && strcmp(argv[i], "--") == 0)
        ++i;
    uint8_t buf[4096];
    int status = 0;
    if (i >= argc) {
        uint32_t crc = 0U;
        uint64_t total = 0U;
        size_t r;
        while ((r = fread(buf, 1U, sizeof(buf), stdin)) > 0U) {
            crc = txt_crc_update(crc, buf, r);
            total += (uint64_t)r;
        }
        printf("%u %llu\n", txt_crc_final(crc, total), (unsigned long long)total);
        return 0;
    }
    for (; i < argc; ++i) {
        FILE* f = strcmp(argv[i], "-") == 0 ? stdin : fopen(argv[i], "rb");
        if (f == NULL) {
            fprintf(stderr, "cksum: %s: %s\n", argv[i], strerror(errno));
            status = 1;
            continue;
        }
        uint32_t crc = 0U;
        uint64_t total = 0U;
        size_t r;
        while ((r = fread(buf, 1U, sizeof(buf), f)) > 0U) {
            crc = txt_crc_update(crc, buf, r);
            total += (uint64_t)r;
        }
        if (f != stdin)
            (void)fclose(f);
        printf("%u %llu %s\n", txt_crc_final(crc, total), (unsigned long long)total, argv[i]);
    }
    return status;
}

int xcu_cmp(int argc, char** argv)
{
    int listMode = 0;
    int silent = 0;
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (strcmp(argv[i], "-l") == 0)
            listMode = 1;
        else if (strcmp(argv[i], "-s") == 0)
            silent = 1;
        else {
            fprintf(stderr, "usage: cmp [-l | -s] file1 file2\n");
            return 2;
        }
        ++i;
    }
    if (argc - i != 2) {
        fprintf(stderr, "usage: cmp [-l | -s] file1 file2\n");
        return 2;
    }
    FILE* f1 = strcmp(argv[i], "-") == 0 ? stdin : fopen(argv[i], "rb");
    FILE* f2 = strcmp(argv[i + 1], "-") == 0 ? stdin : fopen(argv[i + 1], "rb");
    if (f1 == NULL || f2 == NULL) {
        if (!silent)
            fprintf(stderr, "cmp: cannot open input file\n");
        if (f1 != NULL && f1 != stdin)
            (void)fclose(f1);
        if (f2 != NULL && f2 != stdin)
            (void)fclose(f2);
        return 2;
    }
    uint64_t bytePos = 0U;
    uint64_t lineNo = 1U;
    int differ = 0;
    for (;;) {
        int c1 = fgetc(f1);
        int c2 = fgetc(f2);
        if (c1 == EOF && c2 == EOF)
            break;
        ++bytePos;
        if (c1 == EOF || c2 == EOF) {
            differ = 1;
            if (!silent)
                fprintf(stderr, "cmp: EOF on %s\n", c1 == EOF ? argv[i] : argv[i + 1]);
            break;
        }
        if (c1 != c2) {
            differ = 1;
            if (silent)
                break;
            if (listMode) {
                printf("%llu %o %o\n", (unsigned long long)bytePos, (unsigned)c1, (unsigned)c2);
            } else {
                printf("%s %s differ: byte %llu, line %llu\n",
                    argv[i], argv[i + 1],
                    (unsigned long long)bytePos, (unsigned long long)lineNo);
                break;
            }
        }
        if (c1 == '\n')
            ++lineNo;
    }
    if (f1 != stdin)
        (void)fclose(f1);
    if (f2 != stdin)
        (void)fclose(f2);
    return differ;
}

int xcu_comm(int argc, char** argv)
{
    int s1 = 0, s2 = 0, s3 = 0;
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        for (const char* p = argv[i] + 1; *p != '\0'; ++p) {
            if (*p == '1')
                s1 = 1;
            else if (*p == '2')
                s2 = 1;
            else if (*p == '3')
                s3 = 1;
            else {
                fprintf(stderr, "usage: comm [-123] file1 file2\n");
                return 1;
            }
        }
        ++i;
    }
    if (argc - i != 2) {
        fprintf(stderr, "usage: comm [-123] file1 file2\n");
        return 1;
    }
    FILE* f1 = strcmp(argv[i], "-") == 0 ? stdin : fopen(argv[i], "r");
    FILE* f2 = strcmp(argv[i + 1], "-") == 0 ? stdin : fopen(argv[i + 1], "r");
    if (f1 == NULL || f2 == NULL) {
        if (f1 != NULL && f1 != stdin)
            (void)fclose(f1);
        if (f2 != NULL && f2 != stdin)
            (void)fclose(f2);
        return 1;
    }
    char b1[4096];
    char b2[4096];
    char* l1 = fgets(b1, (int)sizeof(b1), f1);
    char* l2 = fgets(b2, (int)sizeof(b2), f2);
    while (l1 != NULL || l2 != NULL) {
        int c = (l1 == NULL) ? 1 : (l2 == NULL ? -1 : strcmp(l1, l2));
        if (c < 0) {
            if (!s1)
                fputs(l1, stdout);
            l1 = fgets(b1, (int)sizeof(b1), f1);
        } else if (c > 0) {
            if (!s2) {
                if (!s1)
                    putchar('\t');
                fputs(l2, stdout);
            }
            l2 = fgets(b2, (int)sizeof(b2), f2);
        } else {
            if (!s3) {
                if (!s1)
                    putchar('\t');
                if (!s2)
                    putchar('\t');
                fputs(l1, stdout);
            }
            l1 = fgets(b1, (int)sizeof(b1), f1);
            l2 = fgets(b2, (int)sizeof(b2), f2);
        }
    }
    if (f1 != stdin)
        (void)fclose(f1);
    if (f2 != stdin)
        (void)fclose(f2);
    return 0;
}

typedef struct {
    size_t start;
    size_t end;
} TxtRange;

static size_t txt_parse_ranges(const char* spec, TxtRange* out, size_t maxR)
{
    size_t n = 0U;
    const char* p = spec;
    while (*p != '\0' && n < maxR) {
        size_t s = 0U, e = 0U;
        int hasS = 0, hasD = 0, hasE = 0;
        while (*p >= '0' && *p <= '9') {
            hasS = 1;
            s = s * 10U + (size_t)(*p++ - '0');
        }
        if (*p == '-') {
            hasD = 1;
            ++p;
            while (*p >= '0' && *p <= '9') {
                hasE = 1;
                e = e * 10U + (size_t)(*p++ - '0');
            }
        }
        if (!hasS && !hasD)
            return 0U;
        if (!hasD)
            e = s;
        else if (!hasS)
            s = 1U;
        else if (!hasE)
            e = 0U;
        if (s == 0U || (e != 0U && e < s))
            return 0U;
        out[n].start = s;
        out[n].end = e;
        ++n;
        if (*p == ',')
            ++p;
        else if (*p != '\0')
            return 0U;
    }
    return n;
}

static int txt_in_ranges(size_t idx, const TxtRange* ranges, size_t n)
{
    for (size_t i = 0U; i < n; ++i) {
        if (idx >= ranges[i].start && (ranges[i].end == 0U || idx <= ranges[i].end))
            return 1;
    }
    return 0;
}

int xcu_cut(int argc, char** argv)
{
    const char* listSpec = NULL;
    char mode = '\0';
    char delim = '\t';
    int suppress = 0;
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if ((argv[i][1] == 'b' || argv[i][1] == 'c' || argv[i][1] == 'f')) {
            mode = argv[i][1];
            if (argv[i][2] != '\0')
                listSpec = argv[i] + 2;
            else if (i + 1 < argc)
                listSpec = argv[++i];
            else
                return 1;
        } else if (argv[i][1] == 'd') {
            delim = (argv[i][2] != '\0') ? argv[i][2] : ((i + 1 < argc) ? argv[++i][0] : '\t');
        } else if (strcmp(argv[i], "-s") == 0) {
            suppress = 1;
        } else if (strcmp(argv[i], "-n") == 0) {
            /* Accepted for POSIX compatibility. */
        } else {
            fprintf(stderr, "usage: cut -b|-c|-f list [-d delim] [-s] [file ...]\n");
            return 1;
        }
        ++i;
    }
    if (listSpec == NULL || mode == '\0') {
        fprintf(stderr, "usage: cut -b|-c|-f list [-d delim] [-s] [file ...]\n");
        return 1;
    }
    TxtRange ranges[64];
    size_t nr = txt_parse_ranges(listSpec, ranges, 64U);
    if (nr == 0U) {
        fprintf(stderr, "cut: invalid range list\n");
        return 1;
    }
    char line[4096];
    int status = 0;
    int first = 1;
    while (first || i < argc) {
        first = 0;
        FILE* f = (i >= argc || strcmp(argv[i], "-") == 0) ? stdin : fopen(argv[i], "r");
        if (f == NULL) {
            fprintf(stderr, "cut: %s: %s\n", argv[i], strerror(errno));
            status = 1;
            ++i;
            continue;
        }
        while (fgets(line, (int)sizeof(line), f) != NULL) {
            size_t len = strlen(line);
            int hasNl = (len > 0U && line[len - 1U] == '\n');
            if (hasNl)
                line[--len] = '\0';
            if (mode == 'f') {
                if (memchr(line, delim, len) == NULL) {
                    if (!suppress) {
                        fputs(line, stdout);
                        if (hasNl)
                            putchar('\n');
                    }
                    continue;
                }
                size_t field = 1U;
                size_t pos = 0U;
                int emitted = 0;
                for (;;) {
                    size_t start = pos;
                    while (pos < len && line[pos] != delim)
                        ++pos;
                    if (txt_in_ranges(field, ranges, nr)) {
                        if (emitted)
                            putchar(delim);
                        (void)fwrite(line + start, 1U, pos - start, stdout);
                        emitted = 1;
                    }
                    if (pos >= len)
                        break;
                    ++pos;
                    ++field;
                }
            } else {
                for (size_t idx = 0U; idx < len; ++idx) {
                    if (txt_in_ranges(idx + 1U, ranges, nr))
                        putchar(line[idx]);
                }
            }
            if (hasNl)
                putchar('\n');
        }
        if (f != stdin)
            (void)fclose(f);
        ++i;
    }
    return status;
}

int xcu_expand(int argc, char** argv)
{
    size_t tabStop = 8U;
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (strcmp(argv[i], "-t") == 0 && i + 1 < argc) {
            long t = strtol(argv[++i], NULL, 10);
            if (t <= 0)
                return 1;
            tabStop = (size_t)t;
        } else {
            return 1;
        }
        ++i;
    }
    int first = 1;
    while (first || i < argc) {
        first = 0;
        FILE* f = (i >= argc || strcmp(argv[i], "-") == 0) ? stdin : fopen(argv[i], "r");
        if (f == NULL)
            return 1;
        size_t col = 0U;
        int c;
        while ((c = fgetc(f)) != EOF) {
            if (c == '\t') {
                size_t sp = tabStop - (col % tabStop);
                for (size_t k = 0U; k < sp; ++k) {
                    putchar(' ');
                    ++col;
                }
            } else {
                putchar(c);
                col = (c == '\n') ? 0U : col + 1U;
            }
        }
        if (f != stdin)
            (void)fclose(f);
        ++i;
    }
    return 0;
}

int xcu_unexpand(int argc, char** argv)
{
    int all = 0;
    size_t tabStop = 8U;
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (strcmp(argv[i], "-a") == 0) {
            all = 1;
        } else if (strcmp(argv[i], "-t") == 0 && i + 1 < argc) {
            long t = strtol(argv[++i], NULL, 10);
            if (t <= 0)
                return 1;
            tabStop = (size_t)t;
        } else {
            return 1;
        }
        ++i;
    }
    int first = 1;
    while (first || i < argc) {
        first = 0;
        FILE* f = (i >= argc || strcmp(argv[i], "-") == 0) ? stdin : fopen(argv[i], "r");
        if (f == NULL)
            return 1;
        size_t col = 0U;
        size_t pendingSpaces = 0U;
        int leading = 1;
        int c;
        while ((c = fgetc(f)) != EOF) {
            if (c == ' ' && (all || leading)) {
                ++pendingSpaces;
                ++col;
                if (col % tabStop == 0U && pendingSpaces > 1U) {
                    putchar('\t');
                    pendingSpaces = 0U;
                }
            } else {
                while (pendingSpaces > 0U) {
                    putchar(' ');
                    --pendingSpaces;
                }
                putchar(c);
                if (c == '\n') {
                    col = 0U;
                    leading = 1;
                } else {
                    if (c == '\t')
                        col += tabStop - (col % tabStop);
                    else {
                        ++col;
                        leading = 0;
                    }
                }
            }
        }
        while (pendingSpaces > 0U) {
            putchar(' ');
            --pendingSpaces;
        }
        if (f != stdin)
            (void)fclose(f);
        ++i;
    }
    return 0;
}

int xcu_fold(int argc, char** argv)
{
    size_t width = 80U;
    int breakSpaces = 0;
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (strcmp(argv[i], "-b") == 0) {
            /* Byte mode matches default ASCII width. */
        } else if (strcmp(argv[i], "-s") == 0) {
            breakSpaces = 1;
        } else if (argv[i][1] == 'w') {
            const char* ws = argv[i][2] != '\0' ? argv[i] + 2 : ((i + 1 < argc) ? argv[++i] : NULL);
            long w = ws != NULL ? strtol(ws, NULL, 10) : 0;
            if (w <= 0)
                return 1;
            width = (size_t)w;
        } else {
            return 1;
        }
        ++i;
    }
    char line[4096];
    int first = 1;
    while (first || i < argc) {
        first = 0;
        FILE* f = (i >= argc || strcmp(argv[i], "-") == 0) ? stdin : fopen(argv[i], "r");
        if (f == NULL)
            return 1;
        while (fgets(line, (int)sizeof(line), f) != NULL) {
            size_t len = strlen(line);
            int hasNl = (len > 0U && line[len - 1U] == '\n');
            if (hasNl)
                line[--len] = '\0';
            size_t off = 0U;
            while (len - off > width) {
                size_t brk = width;
                if (breakSpaces) {
                    for (size_t p = width; p > 0U; --p) {
                        if (line[off + p - 1U] == ' ' || line[off + p - 1U] == '\t') {
                            brk = p;
                            break;
                        }
                    }
                }
                (void)fwrite(line + off, 1U, brk, stdout);
                putchar('\n');
                off += brk;
            }
            fputs(line + off, stdout);
            if (hasNl)
                putchar('\n');
        }
        if (f != stdin)
            (void)fclose(f);
        ++i;
    }
    return 0;
}

int xcu_head(int argc, char** argv)
{
    long lines = 10;
    long bytes = -1;
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (argv[i][1] == 'n') {
            const char* ns = argv[i][2] != '\0' ? argv[i] + 2 : ((i + 1 < argc) ? argv[++i] : NULL);
            if (ns == NULL)
                return 1;
            lines = strtol(ns, NULL, 10);
        } else if (argv[i][1] == 'c') {
            const char* cs = argv[i][2] != '\0' ? argv[i] + 2 : ((i + 1 < argc) ? argv[++i] : NULL);
            if (cs == NULL)
                return 1;
            bytes = strtol(cs, NULL, 10);
        } else if (isdigit((unsigned char)argv[i][1])) {
            lines = strtol(argv[i] + 1, NULL, 10);
        } else {
            return 1;
        }
        ++i;
    }
    int multi = (argc - i > 1);
    int first = 1;
    int status = 0;
    while (first || i < argc) {
        int isFirst = first;
        first = 0;
        FILE* f = (i >= argc || strcmp(argv[i], "-") == 0) ? stdin : fopen(argv[i], "rb");
        if (f == NULL) {
            fprintf(stderr, "head: %s: %s\n", argv[i], strerror(errno));
            status = 1;
            ++i;
            continue;
        }
        if (multi && i < argc)
            printf("%s==> %s <==\n", isFirst ? "" : "\n", argv[i]);
        if (bytes >= 0) {
            for (long k = 0; k < bytes; ++k) {
                int c = fgetc(f);
                if (c == EOF)
                    break;
                putchar(c);
            }
        } else {
            long count = 0;
            int c;
            while (count < lines && (c = fgetc(f)) != EOF) {
                putchar(c);
                if (c == '\n')
                    ++count;
            }
        }
        if (f != stdin)
            (void)fclose(f);
        ++i;
    }
    return status;
}

int xcu_od(int argc, char** argv)
{
    char addrBase = 'o';
    char typeChar = 'o';
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (argv[i][1] == 'A') {
            addrBase = argv[i][2] != '\0' ? argv[i][2] : ((i + 1 < argc) ? argv[++i][0] : 'o');
        } else if (argv[i][1] == 't') {
            typeChar = argv[i][2] != '\0' ? argv[i][2] : ((i + 1 < argc) ? argv[++i][0] : 'o');
        } else if (strcmp(argv[i], "-v") == 0) {
            /* Always emit all lines. */
        } else {
            break;
        }
        ++i;
    }
    FILE* f = (i >= argc || strcmp(argv[i], "-") == 0) ? stdin : fopen(argv[i], "rb");
    if (f == NULL)
        return 1;
    unsigned char buf[16];
    size_t off = 0U;
    size_t n;
    while ((n = fread(buf, 1U, sizeof(buf), f)) > 0U) {
        if (addrBase == 'x')
            printf("%07zx", off);
        else if (addrBase == 'd')
            printf("%07zu", off);
        else if (addrBase == 'o')
            printf("%07zo", off);
        for (size_t k = 0U; k < n; ++k) {
            if (typeChar == 'x')
                printf(" %02x", buf[k]);
            else if (typeChar == 'd' || typeChar == 'u')
                printf(" %3u", buf[k]);
            else if (typeChar == 'c')
                printf(" %c", (buf[k] >= 32 && buf[k] < 127) ? (char)buf[k] : '.');
            else
                printf(" %03o", buf[k]);
        }
        putchar('\n');
        off += n;
    }
    if (addrBase == 'x')
        printf("%07zx\n", off);
    else if (addrBase == 'd')
        printf("%07zu\n", off);
    else if (addrBase == 'o')
        printf("%07zo\n", off);
    if (f != stdin)
        (void)fclose(f);
    return 0;
}

int xcu_paste(int argc, char** argv)
{
    const char* delims = "\t";
    int serial = 0;
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (strcmp(argv[i], "-s") == 0)
            serial = 1;
        else if (argv[i][1] == 'd')
            delims = argv[i][2] != '\0' ? argv[i] + 2 : ((i + 1 < argc) ? argv[++i] : "\t");
        else
            return 1;
        ++i;
    }
    size_t dlen = strlen(delims);
    if (dlen == 0U)
        dlen = 1U;
    int nfiles = argc - i;
    if (nfiles <= 0 || nfiles > 32)
        return 1;
    FILE* files[32];
    for (int k = 0; k < nfiles; ++k) {
        files[k] = strcmp(argv[i + k], "-") == 0 ? stdin : fopen(argv[i + k], "r");
        if (files[k] == NULL)
            return 1;
    }
    char line[2048];
    if (serial) {
        for (int k = 0; k < nfiles; ++k) {
            size_t di = 0U;
            int firstCol = 1;
            while (fgets(line, (int)sizeof(line), files[k]) != NULL) {
                size_t len = strlen(line);
                if (len > 0U && line[len - 1U] == '\n')
                    line[--len] = '\0';
                if (!firstCol) {
                    putchar(delims[di % dlen]);
                    ++di;
                }
                fputs(line, stdout);
                firstCol = 0;
            }
            putchar('\n');
        }
    } else {
        for (;;) {
            int any = 0;
            char* bufs[32];
            char storage[32][512];
            for (int k = 0; k < nfiles; ++k) {
                bufs[k] = fgets(storage[k], (int)sizeof(storage[k]), files[k]);
                if (bufs[k] != NULL) {
                    any = 1;
                    size_t len = strlen(bufs[k]);
                    if (len > 0U && bufs[k][len - 1U] == '\n')
                        bufs[k][len - 1U] = '\0';
                }
            }
            if (!any)
                break;
            for (int k = 0; k < nfiles; ++k) {
                if (k > 0)
                    putchar(delims[(size_t)(k - 1) % dlen]);
                if (bufs[k] != NULL)
                    fputs(bufs[k], stdout);
            }
            putchar('\n');
        }
    }
    for (int k = 0; k < nfiles; ++k) {
        if (files[k] != stdin)
            (void)fclose(files[k]);
    }
    return 0;
}

typedef struct {
    int reverse;
    int numeric;
    int foldCase;
    int skipBlanks;
    char sep;
    int keyField;
} SortOpts;

static SortOpts g_sortOpts;

static const char* txt_sort_key(const char* s)
{
    if (g_sortOpts.keyField > 1) {
        int f = 1;
        while (*s != '\0' && f < g_sortOpts.keyField) {
            if (g_sortOpts.sep != '\0') {
                if (*s == g_sortOpts.sep)
                    ++f;
                ++s;
            } else {
                while (*s != '\0' && (*s == ' ' || *s == '\t'))
                    ++s;
                if (f >= g_sortOpts.keyField)
                    break;
                while (*s != '\0' && *s != ' ' && *s != '\t')
                    ++s;
                ++f;
            }
        }
    }
    if (g_sortOpts.skipBlanks) {
        while (*s == ' ' || *s == '\t')
            ++s;
    }
    return s;
}

static int txt_sort_cmp(const void* a, const void* b)
{
    const char* sa = txt_sort_key(*(const char* const*)a);
    const char* sb = txt_sort_key(*(const char* const*)b);
    int r = 0;
    if (g_sortOpts.numeric) {
        double da = strtod(sa, NULL);
        double db = strtod(sb, NULL);
        r = (da < db) ? -1 : (da > db ? 1 : 0);
    } else if (g_sortOpts.foldCase) {
        r = strcasecmp(sa, sb);
    }
    if (r == 0)
        r = strcmp(*(const char* const*)a, *(const char* const*)b);
    return g_sortOpts.reverse ? -r : r;
}

int xcu_sort(int argc, char** argv)
{
    memset(&g_sortOpts, 0, sizeof(g_sortOpts));
    int unique = 0;
    int checkOnly = 0;
    const char* outPath = NULL;
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (strcmp(argv[i], "-t") == 0 && i + 1 < argc) {
            g_sortOpts.sep = argv[++i][0];
        } else if (strcmp(argv[i], "-k") == 0 && i + 1 < argc) {
            g_sortOpts.keyField = (int)strtol(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            outPath = argv[++i];
        } else {
            for (const char* p = argv[i] + 1; *p != '\0'; ++p) {
                if (*p == 'r')
                    g_sortOpts.reverse = 1;
                else if (*p == 'n')
                    g_sortOpts.numeric = 1;
                else if (*p == 'u')
                    unique = 1;
                else if (*p == 'f')
                    g_sortOpts.foldCase = 1;
                else if (*p == 'b')
                    g_sortOpts.skipBlanks = 1;
                else if (*p == 'c')
                    checkOnly = 1;
            }
        }
        ++i;
    }
    size_t cap = 64U;
    size_t count = 0U;
    char** lines = (char**)malloc(cap * sizeof(char*));
    if (lines == NULL)
        return 1;
    char buf[4096];
    int first = 1;
    while (first || i < argc) {
        first = 0;
        FILE* f = (i >= argc || strcmp(argv[i], "-") == 0) ? stdin : fopen(argv[i], "r");
        if (f == NULL) {
            free(lines);
            return 1;
        }
        while (fgets(buf, (int)sizeof(buf), f) != NULL) {
            size_t len = strlen(buf);
            if (len > 0U && buf[len - 1U] == '\n')
                buf[--len] = '\0';
            if (count == cap) {
                cap *= 2U;
                char** next = (char**)realloc(lines, cap * sizeof(char*));
                if (next == NULL)
                    break;
                lines = next;
            }
            lines[count] = strdup(buf);
            if (lines[count] != NULL)
                ++count;
        }
        if (f != stdin)
            (void)fclose(f);
        ++i;
    }
    if (checkOnly) {
        int bad = 0;
        for (size_t k = 1U; k < count; ++k) {
            int c = txt_sort_cmp(&lines[k - 1U], &lines[k]);
            if (c > 0 || (unique && c == 0)) {
                bad = 1;
                break;
            }
        }
        for (size_t k = 0U; k < count; ++k)
            free(lines[k]);
        free(lines);
        return bad;
    }
    qsort(lines, count, sizeof(char*), txt_sort_cmp);
    FILE* out = outPath != NULL ? fopen(outPath, "w") : stdout;
    if (out == NULL) {
        for (size_t k = 0U; k < count; ++k)
            free(lines[k]);
        free(lines);
        return 1;
    }
    for (size_t k = 0U; k < count; ++k) {
        if (unique && k > 0U && strcmp(lines[k - 1U], lines[k]) == 0)
            continue;
        fputs(lines[k], out);
        fputc('\n', out);
    }
    if (out != stdout)
        (void)fclose(out);
    for (size_t k = 0U; k < count; ++k)
        free(lines[k]);
    free(lines);
    return 0;
}

int xcu_split(int argc, char** argv)
{
    long maxLines = 1000;
    long maxBytes = -1;
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (strcmp(argv[i], "-l") == 0 && i + 1 < argc)
            maxLines = strtol(argv[++i], NULL, 10);
        else if (strcmp(argv[i], "-b") == 0 && i + 1 < argc)
            maxBytes = strtol(argv[++i], NULL, 10);
        else if (strcmp(argv[i], "-a") == 0 && i + 1 < argc)
            ++i;
        else
            return 1;
        ++i;
    }
    const char* inPath = (i < argc) ? argv[i++] : "-";
    const char* prefix = (i < argc) ? argv[i] : "x";
    FILE* f = strcmp(inPath, "-") == 0 ? stdin : fopen(inPath, "rb");
    if (f == NULL)
        return 1;
    int part = 0;
    FILE* out = NULL;
    long curCount = 0;
    int c;
    while ((c = fgetc(f)) != EOF) {
        if (out == NULL) {
            char name[256];
            snprintf(name, sizeof(name), "%s%c%c", prefix, 'a' + (part / 26) % 26, 'a' + (part % 26));
            out = fopen(name, "wb");
            if (out == NULL) {
                if (f != stdin)
                    (void)fclose(f);
                return 1;
            }
            ++part;
            curCount = 0;
        }
        fputc(c, out);
        if (maxBytes > 0) {
            ++curCount;
            if (curCount >= maxBytes) {
                (void)fclose(out);
                out = NULL;
            }
        } else if (c == '\n') {
            ++curCount;
            if (curCount >= maxLines) {
                (void)fclose(out);
                out = NULL;
            }
        }
    }
    if (out != NULL)
        (void)fclose(out);
    if (f != stdin)
        (void)fclose(f);
    return 0;
}

int xcu_tail(int argc, char** argv)
{
    long nLines = 10;
    long nBytes = -1;
    int fromStart = 0;
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (argv[i][1] == 'n') {
            const char* s = argv[i][2] != '\0' ? argv[i] + 2 : ((i + 1 < argc) ? argv[++i] : NULL);
            if (s == NULL)
                return 1;
            if (*s == '+') {
                fromStart = 1;
                ++s;
            }
            nLines = strtol(s, NULL, 10);
        } else if (argv[i][1] == 'c') {
            const char* s = argv[i][2] != '\0' ? argv[i] + 2 : ((i + 1 < argc) ? argv[++i] : NULL);
            if (s == NULL)
                return 1;
            if (*s == '+') {
                fromStart = 1;
                ++s;
            }
            nBytes = strtol(s, NULL, 10);
        } else if (isdigit((unsigned char)argv[i][1])) {
            nLines = strtol(argv[i] + 1, NULL, 10);
        } else {
            return 1;
        }
        ++i;
    }
    FILE* f = (i >= argc || strcmp(argv[i], "-") == 0) ? stdin : fopen(argv[i], "rb");
    if (f == NULL)
        return 1;
    if (nBytes >= 0) {
        size_t cap = 65536U;
        size_t len = 0U;
        unsigned char* buf = (unsigned char*)malloc(cap);
        if (buf == NULL) {
            if (f != stdin)
                (void)fclose(f);
            return 1;
        }
        int c;
        while ((c = fgetc(f)) != EOF) {
            if (len == cap) {
                cap *= 2U;
                unsigned char* next = (unsigned char*)realloc(buf, cap);
                if (next == NULL)
                    break;
                buf = next;
            }
            buf[len++] = (unsigned char)c;
        }
        size_t start = fromStart ? (nBytes > 0 ? (size_t)(nBytes - 1) : 0U)
                                 : ((size_t)nBytes < len ? len - (size_t)nBytes : 0U);
        if (start < len)
            (void)fwrite(buf + start, 1U, len - start, stdout);
        free(buf);
    } else {
        size_t cap = 64U;
        size_t count = 0U;
        char** lines = (char**)malloc(cap * sizeof(char*));
        char buf[4096];
        while (fgets(buf, (int)sizeof(buf), f) != NULL) {
            if (count == cap) {
                cap *= 2U;
                char** next = (char**)realloc(lines, cap * sizeof(char*));
                if (next == NULL)
                    break;
                lines = next;
            }
            lines[count++] = strdup(buf);
        }
        size_t start = fromStart ? (nLines > 0 ? (size_t)(nLines - 1) : 0U)
                                 : ((size_t)nLines < count ? count - (size_t)nLines : 0U);
        for (size_t k = start; k < count; ++k)
            fputs(lines[k], stdout);
        for (size_t k = 0U; k < count; ++k)
            free(lines[k]);
        free(lines);
    }
    if (f != stdin)
        (void)fclose(f);
    return 0;
}

int xcu_tee(int argc, char** argv)
{
    int append = 0;
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        for (const char* p = argv[i] + 1; *p != '\0'; ++p) {
            if (*p == 'a')
                append = 1;
            else if (*p == 'i')
                continue;
            else
                return 1;
        }
        ++i;
    }
    FILE* outs[32];
    int nout = 0;
    int status = 0;
    for (; i < argc && nout < 32; ++i) {
        FILE* f = fopen(argv[i], append ? "ab" : "wb");
        if (f == NULL) {
            fprintf(stderr, "tee: %s: %s\n", argv[i], strerror(errno));
            status = 1;
            continue;
        }
        outs[nout++] = f;
    }
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1U, sizeof(buf), stdin)) > 0U) {
        (void)fwrite(buf, 1U, n, stdout);
        for (int k = 0; k < nout; ++k)
            (void)fwrite(buf, 1U, n, outs[k]);
    }
    for (int k = 0; k < nout; ++k)
        (void)fclose(outs[k]);
    return status;
}

static size_t txt_expand_tr(const char* spec, unsigned char* out, size_t maxOut)
{
    size_t n = 0U;
    const char* p = spec;
    while (*p != '\0' && n < maxOut) {
        if (strncmp(p, "[:lower:]", 9U) == 0) {
            for (int c = 'a'; c <= 'z' && n < maxOut; ++c)
                out[n++] = (unsigned char)c;
            p += 9;
            continue;
        }
        if (strncmp(p, "[:upper:]", 9U) == 0) {
            for (int c = 'A'; c <= 'Z' && n < maxOut; ++c)
                out[n++] = (unsigned char)c;
            p += 9;
            continue;
        }
        if (strncmp(p, "[:digit:]", 9U) == 0) {
            for (int c = '0'; c <= '9' && n < maxOut; ++c)
                out[n++] = (unsigned char)c;
            p += 9;
            continue;
        }
        if (strncmp(p, "[:space:]", 9U) == 0) {
            const char sp[] = " \t\n\r\v\f";
            for (size_t k = 0U; k < 6U && n < maxOut; ++k)
                out[n++] = (unsigned char)sp[k];
            p += 9;
            continue;
        }
        unsigned char c1 = 0U;
        if (*p == '\\' && p[1] != '\0') {
            ++p;
            if (*p == 'n')
                c1 = '\n';
            else if (*p == 't')
                c1 = '\t';
            else if (*p == 'r')
                c1 = '\r';
            else if (*p >= '0' && *p <= '7') {
                int v = 0;
                for (int k = 0; k < 3 && *p >= '0' && *p <= '7'; ++k)
                    v = (v << 3) | (*p++ - '0');
                c1 = (unsigned char)(v & 0xFF);
                out[n++] = c1;
                continue;
            } else
                c1 = (unsigned char)*p;
            ++p;
        } else {
            c1 = (unsigned char)*p++;
        }
        if (*p == '-' && p[1] != '\0') {
            ++p;
            unsigned char c2 = (unsigned char)*p++;
            for (unsigned int c = c1; c <= c2 && n < maxOut; ++c)
                out[n++] = (unsigned char)c;
        } else {
            out[n++] = c1;
        }
    }
    return n;
}

int xcu_tr(int argc, char** argv)
{
    int del = 0, sq = 0, comp = 0;
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        for (const char* p = argv[i] + 1; *p != '\0'; ++p) {
            if (*p == 'd')
                del = 1;
            else if (*p == 's')
                sq = 1;
            else if (*p == 'c' || *p == 'C')
                comp = 1;
            else
                return 1;
        }
        ++i;
    }
    if (i >= argc)
        return 1;
    unsigned char s1[512], s2[512];
    size_t n1 = txt_expand_tr(argv[i++], s1, sizeof(s1));
    size_t n2 = (i < argc) ? txt_expand_tr(argv[i], s2, sizeof(s2)) : 0U;
    unsigned char inSet1[256];
    memset(inSet1, 0, sizeof(inSet1));
    for (size_t k = 0U; k < n1; ++k)
        inSet1[s1[k]] = 1;
    int map[256];
    for (int c = 0; c < 256; ++c)
        map[c] = c;
    if (!del && n2 > 0U) {
        for (size_t k = 0U; k < n1; ++k)
            map[s1[k]] = s2[k < n2 ? k : n2 - 1U];
    }
    int prev = -1;
    int c;
    while ((c = fgetc(stdin)) != EOF) {
        int member = inSet1[c] ? 1 : 0;
        if (comp)
            member = !member;
        if (del && member)
            continue;
        int out = (!del && n2 > 0U) ? map[c] : c;
        if (sq && out == prev && (member || (n2 > 0U && memchr(s2, out, n2) != NULL)))
            continue;
        putchar(out);
        prev = out;
    }
    return 0;
}

int xcu_uniq(int argc, char** argv)
{
    int countMode = 0, dupOnly = 0, uniqOnly = 0;
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        for (const char* p = argv[i] + 1; *p != '\0'; ++p) {
            if (*p == 'c')
                countMode = 1;
            else if (*p == 'd')
                dupOnly = 1;
            else if (*p == 'u')
                uniqOnly = 1;
            else
                return 1;
        }
        ++i;
    }
    FILE* in = (i < argc && strcmp(argv[i], "-") != 0) ? fopen(argv[i], "r") : stdin;
    FILE* out = (i + 1 < argc) ? fopen(argv[i + 1], "w") : stdout;
    if (in == NULL || out == NULL) {
        if (in != NULL && in != stdin)
            (void)fclose(in);
        if (out != NULL && out != stdout)
            (void)fclose(out);
        return 1;
    }
    char prev[4096];
    char cur[4096];
    int hasPrev = 0;
    unsigned long cnt = 0UL;
    while (fgets(cur, (int)sizeof(cur), in) != NULL) {
        if (!hasPrev) {
            strcpy(prev, cur);
            cnt = 1UL;
            hasPrev = 1;
        } else if (strcmp(prev, cur) == 0) {
            ++cnt;
        } else {
            int emit = (!dupOnly && !uniqOnly) || (dupOnly && cnt > 1UL) || (uniqOnly && cnt == 1UL);
            if (emit) {
                if (countMode)
                    fprintf(out, "%lu ", cnt);
                fputs(prev, out);
            }
            strcpy(prev, cur);
            cnt = 1UL;
        }
    }
    if (hasPrev) {
        int emit = (!dupOnly && !uniqOnly) || (dupOnly && cnt > 1UL) || (uniqOnly && cnt == 1UL);
        if (emit) {
            if (countMode)
                fprintf(out, "%lu ", cnt);
            fputs(prev, out);
        }
    }
    if (in != stdin)
        (void)fclose(in);
    if (out != stdout)
        (void)fclose(out);
    return 0;
}

int xcu_wc(int argc, char** argv)
{
    int showL = 0, showW = 0, showC = 0;
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        for (const char* p = argv[i] + 1; *p != '\0'; ++p) {
            if (*p == 'l')
                showL = 1;
            else if (*p == 'w')
                showW = 1;
            else if (*p == 'c' || *p == 'm')
                showC = 1;
            else
                return 1;
        }
        ++i;
    }
    if (!showL && !showW && !showC)
        showL = showW = showC = 1;
    int nfiles = argc - i;
    uint64_t totL = 0U, totW = 0U, totC = 0U;
    int first = 1;
    int status = 0;
    while (first || i < argc) {
        first = 0;
        const char* name = (i < argc) ? argv[i] : NULL;
        FILE* f = (name == NULL || strcmp(name, "-") == 0) ? stdin : fopen(name, "rb");
        if (f == NULL) {
            fprintf(stderr, "wc: %s: %s\n", name, strerror(errno));
            status = 1;
            ++i;
            continue;
        }
        uint64_t nl = 0U, nw = 0U, nc = 0U;
        int inWord = 0;
        int c;
        while ((c = fgetc(f)) != EOF) {
            ++nc;
            if (c == '\n')
                ++nl;
            if (isspace(c)) {
                inWord = 0;
            } else if (!inWord) {
                inWord = 1;
                ++nw;
            }
        }
        if (f != stdin)
            (void)fclose(f);
        totL += nl;
        totW += nw;
        totC += nc;
        int printed = 0;
        if (showL) {
            printf("%llu", (unsigned long long)nl);
            printed = 1;
        }
        if (showW) {
            printf("%s%llu", printed ? " " : "", (unsigned long long)nw);
            printed = 1;
        }
        if (showC)
            printf("%s%llu", printed ? " " : "", (unsigned long long)nc);
        if (name != NULL)
            printf(" %s", name);
        putchar('\n');
        ++i;
    }
    if (nfiles > 1) {
        int printed = 0;
        if (showL) {
            printf("%llu", (unsigned long long)totL);
            printed = 1;
        }
        if (showW) {
            printf("%s%llu", printed ? " " : "", (unsigned long long)totW);
            printed = 1;
        }
        if (showC)
            printf("%s%llu", printed ? " " : "", (unsigned long long)totC);
        puts(" total");
    }
    return status;
}
