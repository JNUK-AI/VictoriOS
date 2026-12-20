/* First-party POSIX.1-2024 lp print spooler utility. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int spoolFile(FILE* in, const char* dest, const char* title, int copies, int jobId)
{
    (void)mkdir("/var", 0755);
    (void)mkdir("/var/spool", 0755);
    (void)mkdir("/var/spool/lp", 0755);

    char jobPath[128];
    snprintf(jobPath, sizeof(jobPath), "/var/spool/lp/job-%d", jobId);
    FILE* out = fopen(jobPath, "wb");
    if (out == NULL) {
        fprintf(stderr, "lp: cannot create spool file %s\n", jobPath);
        return 1;
    }

    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1U, sizeof(buf), in)) > 0U)
        (void)fwrite(buf, 1U, n, out);
    (void)fclose(out);

    char metaPath[128];
    snprintf(metaPath, sizeof(metaPath), "/var/spool/lp/job-%d.meta", jobId);
    FILE* meta = fopen(metaPath, "w");
    if (meta != NULL) {
        fprintf(meta, "dest=%s\ncopies=%d\ntitle=%s\n",
            dest, copies, title != NULL ? title : "");
        (void)fclose(meta);
    }

    printf("request id is %s-%d (1 file(s))\n", dest, jobId);
    return 0;
}

int main(int argc, char** argv)
{
    const char* dest = getenv("LPDEST");
    if (dest == NULL || dest[0] == '\0')
        dest = getenv("PRINTER");
    if (dest == NULL || dest[0] == '\0')
        dest = "default";
    const char* title = NULL;
    int copies = 1;
    int copyFlag = 0;
    int i = 1;

    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (strcmp(argv[i], "-c") == 0)
            copyFlag = 1;
        else if (strcmp(argv[i], "-d") == 0 && i + 1 < argc)
            dest = argv[++i];
        else if (strcmp(argv[i], "-n") == 0 && i + 1 < argc)
            copies = atoi(argv[++i]);
        else if (strcmp(argv[i], "-t") == 0 && i + 1 < argc)
            title = argv[++i];
        else {
            fprintf(stderr, "usage: lp [-c] [-d dest] [-n copies] [-t title] [file ...]\n");
            return 1;
        }
        ++i;
    }
    (void)copyFlag;
    if (copies < 1)
        copies = 1;

    int jobId = (int)getpid();
    if (i >= argc)
        return spoolFile(stdin, dest, title, copies, jobId);

    int status = 0;
    for (; i < argc; ++i) {
        FILE* f = strcmp(argv[i], "-") == 0 ? stdin : fopen(argv[i], "rb");
        if (f == NULL) {
            fprintf(stderr, "lp: cannot open %s\n", argv[i]);
            status = 1;
            continue;
        }
        if (spoolFile(f, dest, title != NULL ? title : argv[i], copies, jobId++) != 0)
            status = 1;
        if (f != stdin)
            (void)fclose(f);
    }
    return status;
}
