/* First-party POSIX.1-2024 gettext utility backed by <libintl.h>. */
#include <libintl.h>
#include <stdio.h>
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
    int noNewline = 0;
    int shellMode = 0;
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
        } else if (strcmp(argv[i], "-n") == 0) {
            noNewline = 1;
        } else if (strcmp(argv[i], "-s") == 0) {
            shellMode = 1;
        } else {
            fprintf(stderr, "usage: gettext [-d domain] [-e] [-n] [-s] [textdomain] msgid\n");
            return 1;
        }
        ++i;
    }

    if (i >= argc) {
        fprintf(stderr, "usage: gettext [-d domain] [-e] [-n] [-s] [textdomain] msgid\n");
        return 1;
    }

    if (shellMode) {
        for (; i < argc; ++i) {
            const char* out = domain != NULL ? dgettext(domain, argv[i]) : gettext(argv[i]);
            printEscaped(out, expand);
            if (i + 1 < argc)
                putchar(' ');
        }
        if (!noNewline)
            putchar('\n');
        return 0;
    }

    const char* msgid = argv[i];
    if (i + 1 < argc && domain == NULL) {
        domain = argv[i];
        msgid = argv[i + 1];
    }
    const char* out = domain != NULL ? dgettext(domain, msgid) : gettext(msgid);
    printEscaped(out, expand);
    return 0;
}
