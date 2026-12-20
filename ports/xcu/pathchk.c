/* First-party POSIX.1-2024 pathchk utility. */
#include <limits.h>
#include <stdio.h>
#include <string.h>

static int isPortableChar(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
        || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
}

static int checkOne(const char* path, int portable, int extra)
{
    if (path[0] == '\0') {
        if (extra) {
            fprintf(stderr, "pathchk: empty pathname\n");
            return 1;
        }
        return 0;
    }

    const size_t maxPath = portable ? 256U : (size_t)PATH_MAX;
    const size_t maxName = portable ? 14U : (size_t)NAME_MAX;
    size_t compLen = 0U;
    size_t total = 0U;
    int compStart = 1;

    while (path[total] != '\0') {
        const char c = path[total];
        if (c == '/') {
            compLen = 0U;
            compStart = 1;
        } else {
            if (extra && compStart && c == '-') {
                fprintf(stderr, "pathchk: %s: leading hyphen in component\n", path);
                return 1;
            }
            if (portable && !isPortableChar(c)) {
                fprintf(stderr, "pathchk: %s: non-portable character '%c'\n", path, c);
                return 1;
            }
            ++compLen;
            if (compLen > maxName) {
                fprintf(stderr, "pathchk: %s: component exceeds %zu bytes\n", path, maxName);
                return 1;
            }
            compStart = 0;
        }
        ++total;
    }

    if (total >= maxPath) {
        fprintf(stderr, "pathchk: %s: pathname exceeds %zu bytes\n", path, maxPath);
        return 1;
    }
    return 0;
}

int main(int argc, char** argv)
{
    int portable = 0;
    int extra = 0;
    int i = 1;

    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        for (const char* p = argv[i] + 1; *p != '\0'; ++p) {
            if (*p == 'p')
                portable = 1;
            else if (*p == 'P')
                extra = 1;
            else {
                fprintf(stderr, "usage: pathchk [-p] [-P] pathname...\n");
                return 1;
            }
        }
        ++i;
    }

    if (i >= argc) {
        fprintf(stderr, "usage: pathchk [-p] [-P] pathname...\n");
        return 1;
    }

    int status = 0;
    for (; i < argc; ++i) {
        if (checkOne(argv[i], portable, extra) != 0)
            status = 1;
    }
    return status;
}
