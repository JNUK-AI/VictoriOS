/* First-party POSIX.1-2024 pr pagination utility. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void printOffset(int offset)
{
    for (int i = 0; i < offset; ++i)
        putchar(' ');
}

static void printHeader(const char* name, int page, int offset)
{
    putchar('\n');
    printOffset(offset);
    printf("%s Page %d\n\n", name, page);
}

static void formatFile(
    FILE* f, const char* name, int pageLen, int firstPage, int noHeaders,
    int doubleSpace, int numberLines, char numSep, int numWidth, int offset, int width)
{
    (void)width;
    const int bodyLines = noHeaders ? pageLen : (pageLen > 10 ? pageLen - 10 : pageLen);
    char line[2048];
    int lineNum = 1;
    int page = 1;
    int lineInPage = 0;

    while (fgets(line, (int)sizeof(line), f) != NULL) {
        if (lineInPage == 0 && !noHeaders && page >= firstPage)
            printHeader(name, page, offset);
        if (page >= firstPage) {
            printOffset(offset);
            if (numberLines)
                printf("%*d%c", numWidth, lineNum, numSep);
            fputs(line, stdout);
            if (doubleSpace)
                putchar('\n');
        }
        ++lineNum;
        lineInPage += doubleSpace ? 2 : 1;
        if (lineInPage >= bodyLines) {
            if (!noHeaders && page >= firstPage)
                fputs("\n\n\n", stdout);
            lineInPage = 0;
            ++page;
        }
    }
    if (lineInPage > 0 && !noHeaders && page >= firstPage)
        fputs("\n\n", stdout);
}

int main(int argc, char** argv)
{
    int pageLen = 66;
    int firstPage = 1;
    int columns = 1;
    int across = 0;
    int merge = 0;
    int doubleSpace = 0;
    int noHeaders = 0;
    int numberLines = 0;
    char numSep = '\t';
    int numWidth = 5;
    int offset = 0;
    int width = 72;
    char sepChar = '\t';
    int useSep = 0;
    const char* header = NULL;
    int i = 1;

    while (i < argc) {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (argv[i][0] == '+') {
            firstPage = atoi(argv[i] + 1);
            if (firstPage < 1)
                firstPage = 1;
            ++i;
            continue;
        }
        if (argv[i][0] != '-' || argv[i][1] == '\0')
            break;
        if (argv[i][1] >= '0' && argv[i][1] <= '9') {
            columns = atoi(argv[i] + 1);
            ++i;
            continue;
        }
        if (strcmp(argv[i], "-a") == 0)
            across = 1;
        else if (strcmp(argv[i], "-d") == 0)
            doubleSpace = 1;
        else if (strcmp(argv[i], "-m") == 0)
            merge = 1;
        else if (strcmp(argv[i], "-t") == 0)
            noHeaders = 1;
        else if (strcmp(argv[i], "-h") == 0 && i + 1 < argc)
            header = argv[++i];
        else if (strcmp(argv[i], "-l") == 0 && i + 1 < argc)
            pageLen = atoi(argv[++i]);
        else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc)
            offset = atoi(argv[++i]);
        else if (strcmp(argv[i], "-w") == 0 && i + 1 < argc)
            width = atoi(argv[++i]);
        else if (strncmp(argv[i], "-n", 2U) == 0) {
            numberLines = 1;
            if (argv[i][2] != '\0') {
                numSep = argv[i][2];
                if (argv[i][3] != '\0')
                    numWidth = atoi(argv[i] + 3);
            }
        } else if (strncmp(argv[i], "-s", 2U) == 0) {
            useSep = 1;
            sepChar = argv[i][2] != '\0' ? argv[i][2] : '\t';
        } else {
            fprintf(stderr, "usage: pr [+page] [-cols] [-admt] [-h hdr] [-l lines] [-n[c[k]]] [-o off] [-s[c]] [-w width] [file ...]\n");
            return 1;
        }
        ++i;
    }
    (void)across;
    (void)columns;
    (void)useSep;

    if (merge && i < argc) {
        FILE* files[16];
        int nf = 0;
        for (; i < argc && nf < 16; ++i) {
            files[nf] = strcmp(argv[i], "-") == 0 ? stdin : fopen(argv[i], "r");
            if (files[nf] == NULL) {
                fprintf(stderr, "pr: cannot open %s\n", argv[i]);
                return 1;
            }
            ++nf;
        }
        char buf[512];
        for (;;) {
            int any = 0;
            for (int k = 0; k < nf; ++k) {
                if (k > 0)
                    putchar(sepChar);
                if (fgets(buf, (int)sizeof(buf), files[k]) != NULL) {
                    size_t len = strlen(buf);
                    while (len > 0U && buf[len - 1U] == '\n')
                        buf[--len] = '\0';
                    fputs(buf, stdout);
                    any = 1;
                }
            }
            if (!any)
                break;
            putchar('\n');
        }
        for (int k = 0; k < nf; ++k) {
            if (files[k] != stdin)
                (void)fclose(files[k]);
        }
        return 0;
    }

    if (i >= argc) {
        formatFile(stdin, header != NULL ? header : "", pageLen, firstPage, noHeaders,
            doubleSpace, numberLines, numSep, numWidth, offset, width);
        return 0;
    }

    int status = 0;
    for (; i < argc; ++i) {
        FILE* f = strcmp(argv[i], "-") == 0 ? stdin : fopen(argv[i], "r");
        if (f == NULL) {
            fprintf(stderr, "pr: cannot open %s\n", argv[i]);
            status = 1;
            continue;
        }
        formatFile(f, header != NULL ? header : argv[i], pageLen, firstPage, noHeaders,
            doubleSpace, numberLines, numSep, numWidth, offset, width);
        if (f != stdin)
            (void)fclose(f);
    }
    return status;
}
