/* First-party POSIX.1-2024 ngettext utility backed by <libintl.h>. */
#include <libintl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void printEscaped(const char* s, int expand)
{
    for (const char* p = s; *p != '\0'; ++p) {
        if (expand && *p == '\\' && p[1] != '\0') {
            ++p;
            switch (*p) {
            case 'n':
                putchar('\n');
                break;
            case 't':
                putchar('\t');
                break;
            case 'r':
                putchar('\r');
                break;
            case '\\':
                putchar('\\');
                break;
            default:
                putchar('\\');
                putchar(*p);
                break;
            }
        } else {
            putchar(*p);
        }
    }
}

int main(int argc, char** argv)
{
    const char* domain = NULL;
    int expand = 0;
    int i = 1;

    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (strcmp(argv[i], "-d") == 0 && i + 1 < argc) {
            domain = argv[++i];
        } else if (strcmp(argv[i], "-e") == 0) {
            expand = 1;
        } else {
            fprintf(stderr, "usage: ngettext [-d domain] [-e] [textdomain] msgid msgid-plural count\n");
            return 1;
        }
        ++i;
    }

    const int rem = argc - i;
    if (rem != 3 && rem != 4) {
        fprintf(stderr, "usage: ngettext [-d domain] [-e] [textdomain] msgid msgid-plural count\n");
        return 1;
    }

    const char* msgid = NULL;
    const char* plural = NULL;
    const char* countStr = NULL;
    if (rem == 4) {
        domain = argv[i];
        msgid = argv[i + 1];
        plural = argv[i + 2];
        countStr = argv[i + 3];
    } else {
        msgid = argv[i];
        plural = argv[i + 1];
        countStr = argv[i + 2];
    }

    char* end = NULL;
    const unsigned long count = strtoul(countStr, &end, 10);
    if (end == countStr || (end != NULL && *end != '\0')) {
        fprintf(stderr, "ngettext: invalid count '%s'\n", countStr);
        return 1;
    }

    const char* out = domain != NULL ? dngettext(domain, msgid, plural, count)
                                     : ngettext(msgid, plural, count);
    printEscaped(out, expand);
    return 0;
}
