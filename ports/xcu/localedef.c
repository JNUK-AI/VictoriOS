/* First-party POSIX.1-2024 localedef utility. */
#include <stdio.h>
#include <string.h>

int main(int argc, char** argv)
{
    const char* charmap = NULL;
    const char* inputFile = NULL;
    const char* codeset = "UTF-8";
    int force = 0;
    int i = 1;

    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "-c") == 0) {
            force = 1;
        } else if (strcmp(argv[i], "-f") == 0 && i + 1 < argc) {
            charmap = argv[++i];
        } else if (strcmp(argv[i], "-i") == 0 && i + 1 < argc) {
            inputFile = argv[++i];
        } else if (strcmp(argv[i], "-u") == 0 && i + 1 < argc) {
            codeset = argv[++i];
        } else {
            fprintf(stderr, "usage: localedef [-c] [-f charmap] [-i inputfile] [-u codeset] name\n");
            return 1;
        }
        ++i;
    }
    (void)force;

    if (i >= argc) {
        fprintf(stderr, "usage: localedef [-c] [-f charmap] [-i inputfile] [-u codeset] name\n");
        return 1;
    }

    const char* outName = argv[i];
    FILE* in = inputFile != NULL ? fopen(inputFile, "r") : stdin;
    if (in == NULL) {
        fprintf(stderr, "localedef: cannot open input %s\n", inputFile);
        return 1;
    }

    int sections = 0;
    char line[512];
    while (fgets(line, (int)sizeof(line), in) != NULL) {
        if (strncmp(line, "LC_CTYPE", 8U) == 0 || strncmp(line, "LC_NUMERIC", 10U) == 0
            || strncmp(line, "LC_TIME", 7U) == 0 || strncmp(line, "LC_COLLATE", 10U) == 0
            || strncmp(line, "LC_MONETARY", 11U) == 0 || strncmp(line, "LC_MESSAGES", 11U) == 0) {
            ++sections;
        }
    }
    if (in != stdin)
        (void)fclose(in);

    FILE* out = fopen(outName, "w");
    if (out == NULL) {
        fprintf(stderr, "localedef: cannot create %s\n", outName);
        return 1;
    }
    fprintf(out, "VICTORIOS_LOCALE=1\n");
    fprintf(out, "NAME=%s\n", outName);
    fprintf(out, "CODESET=%s\n", codeset);
    fprintf(out, "CHARMAP=%s\n", charmap != NULL ? charmap : "UTF-8");
    fprintf(out, "SECTIONS=%d\n", sections);
    (void)fclose(out);
    return 0;
}
