/* First-party POSIX.1-2024 locale utility. */
#include <langinfo.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char* lookupKeyword(const char* name)
{
    if (strcmp(name, "charmap") == 0)
        return nl_langinfo(CODESET);
    if (strcmp(name, "decimal_point") == 0)
        return nl_langinfo(RADIXCHAR);
    if (strcmp(name, "thousands_sep") == 0)
        return nl_langinfo(THOUSEP);
    if (strcmp(name, "yesexpr") == 0)
        return nl_langinfo(YESEXPR);
    if (strcmp(name, "noexpr") == 0)
        return nl_langinfo(NOEXPR);
    if (strcmp(name, "d_fmt") == 0)
        return nl_langinfo(D_FMT);
    if (strcmp(name, "t_fmt") == 0)
        return nl_langinfo(T_FMT);
    return NULL;
}

int main(int argc, char** argv)
{
    int listLocales = 0;
    int listCharmaps = 0;
    int showCategory = 0;
    int showKeyword = 0;
    int i = 1;

    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        for (const char* p = argv[i] + 1; *p != '\0'; ++p) {
            if (*p == 'a')
                listLocales = 1;
            else if (*p == 'm')
                listCharmaps = 1;
            else if (*p == 'c')
                showCategory = 1;
            else if (*p == 'k')
                showKeyword = 1;
            else {
                fprintf(stderr, "usage: locale [-a | -m | -ck name ...]\n");
                return 1;
            }
        }
        ++i;
    }

    (void)setlocale(LC_ALL, "");

    if (listLocales) {
        puts("C\nPOSIX\nC.utf8\nen_US.utf8");
        return 0;
    }
    if (listCharmaps) {
        puts("UTF-8\nASCII\nISO-8859-1");
        return 0;
    }

    if (i >= argc) {
        const char* lang = getenv("LANG");
        if (lang == NULL || lang[0] == '\0')
            lang = "C";
        printf("LANG=%s\n", lang);
        printf("LC_CTYPE=\"%s\"\n", lang);
        printf("LC_NUMERIC=\"%s\"\n", lang);
        printf("LC_TIME=\"%s\"\n", lang);
        printf("LC_COLLATE=\"%s\"\n", lang);
        printf("LC_MONETARY=\"%s\"\n", lang);
        printf("LC_MESSAGES=\"%s\"\n", lang);
        printf("LC_ALL=\n");
        return 0;
    }

    for (; i < argc; ++i) {
        const char* kw = argv[i];
        const char* val = lookupKeyword(kw);
        if (val == NULL) {
            fprintf(stderr, "locale: unknown keyword %s\n", kw);
            return 1;
        }
        if (showCategory)
            puts("LC_ALL");
        if (showKeyword)
            printf("%s=\"%s\"\n", kw, val);
        else
            puts(val);
    }
    return 0;
}
