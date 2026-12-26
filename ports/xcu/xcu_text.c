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
        uint32_t crc   = 0U;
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
        uint32_t crc   = 0U;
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
    int silent   = 0;
    int i        = 1;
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
    uint64_t lineNo  = 1U;
    int differ       = 0;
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
                printf("%s %s differ: byte %llu, line %llu\n", argv[i], argv[i + 1], (unsigned long long)bytePos,
                    (unsigned long long)lineNo);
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
    size_t n      = 0U;
    const char* p = spec;
    while (*p != '\0' && n < maxR) {
        size_t s = 0U, e = 0U;
        int hasS = 0, hasD = 0, hasE = 0;
        while (*p >= '0' && *p <= '9') {
            hasS = 1;
            s    = s * 10U + (size_t)(*p++ - '0');
        }
        if (*p == '-') {
            hasD = 1;
            ++p;
            while (*p >= '0' && *p <= '9') {
                hasE = 1;
                e    = e * 10U + (size_t)(*p++ - '0');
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
        out[n].end   = e;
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
    char mode            = '\0';
    char delim           = '\t';
    int suppress         = 0;
    int i                = 1;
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
    int first  = 1;
    while (first || i < argc) {
        first   = 0;
        FILE* f = (i >= argc || strcmp(argv[i], "-") == 0) ? stdin : fopen(argv[i], "r");
        if (f == NULL) {
            fprintf(stderr, "cut: %s: %s\n", argv[i], strerror(errno));
            status = 1;
            ++i;
            continue;
        }
        while (fgets(line, (int)sizeof(line), f) != NULL) {
            size_t len = strlen(line);
            int hasNl  = (len > 0U && line[len - 1U] == '\n');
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
                size_t pos   = 0U;
                int emitted  = 0;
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
    int i          = 1;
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
        first   = 0;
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
    int all        = 0;
    size_t tabStop = 8U;
    int i          = 1;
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
        first   = 0;
        FILE* f = (i >= argc || strcmp(argv[i], "-") == 0) ? stdin : fopen(argv[i], "r");
        if (f == NULL)
            return 1;
        size_t col           = 0U;
        size_t pendingSpaces = 0U;
        int leading          = 1;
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
                    col     = 0U;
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
    size_t width    = 80U;
    int breakSpaces = 0;
    int i           = 1;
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
            long w         = ws != NULL ? strtol(ws, NULL, 10) : 0;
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
        first   = 0;
        FILE* f = (i >= argc || strcmp(argv[i], "-") == 0) ? stdin : fopen(argv[i], "r");
        if (f == NULL)
            return 1;
        while (fgets(line, (int)sizeof(line), f) != NULL) {
            size_t len = strlen(line);
            int hasNl  = (len > 0U && line[len - 1U] == '\n');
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
    int i      = 1;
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
    int multi  = (argc - i > 1);
    int first  = 1;
    int status = 0;
    while (first || i < argc) {
        int isFirst = first;
        first       = 0;
        FILE* f     = (i >= argc || strcmp(argv[i], "-") == 0) ? stdin : fopen(argv[i], "rb");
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
    int i         = 1;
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
