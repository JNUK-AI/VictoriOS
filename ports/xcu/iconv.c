/* First-party POSIX.1-2024 iconv utility backed by iconv_open/iconv/iconv_close. */
#include <errno.h>
#include <iconv.h>
#include <stdio.h>
#include <string.h>

static int convertStream(iconv_t cd, FILE* in, int omitInvalid, int silent)
{
    char inBuf[4096];
    char outBuf[4096];
    size_t pending = 0U;

    for (;;) {
        const size_t got = fread(inBuf + pending, 1U, sizeof(inBuf) - pending, in);
        pending += got;
        if (pending == 0U)
            break;

        char* inPtr = inBuf;
        size_t inLeft = pending;
        while (inLeft > 0U) {
            char* outPtr = outBuf;
            size_t outLeft = sizeof(outBuf);
            const size_t rc = iconv(cd, &inPtr, &inLeft, &outPtr, &outLeft);
            const size_t produced = sizeof(outBuf) - outLeft;
            if (produced > 0U)
                (void)fwrite(outBuf, 1U, produced, stdout);
            if (rc == (size_t)-1) {
                if (errno == E2BIG)
                    continue;
                if (errno == EINVAL && got > 0U)
                    break;
                if (omitInvalid) {
                    ++inPtr;
                    --inLeft;
                    continue;
                }
                if (!silent)
                    fprintf(stderr, "iconv: conversion error: %s\n", strerror(errno));
                return 1;
            }
        }
        if (inLeft > 0U)
            memmove(inBuf, inPtr, inLeft);
        pending = inLeft;
        if (got == 0U)
            break;
    }
    return 0;
}

int main(int argc, char** argv)
{
    const char* fromCode = "UTF-8";
    const char* toCode = "UTF-8";
    int omitInvalid = 0;
    int silent = 0;
    int listMode = 0;
    int i = 1;

    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (strcmp(argv[i], "-f") == 0 && i + 1 < argc) {
            fromCode = argv[++i];
        } else if (strcmp(argv[i], "-t") == 0 && i + 1 < argc) {
            toCode = argv[++i];
        } else if (strcmp(argv[i], "-l") == 0) {
            listMode = 1;
        } else if (strcmp(argv[i], "-c") == 0) {
            omitInvalid = 1;
        } else if (strcmp(argv[i], "-s") == 0) {
            silent = 1;
        } else {
            fprintf(stderr, "usage: iconv [-c] [-s] [-f fromcode] [-t tocode] [file ...]\n");
            return 1;
        }
        ++i;
    }

    if (listMode) {
        puts("ASCII\nISO-8859-1\nLATIN1\nUCS-2\nUTF-8\nUTF-16");
        return 0;
    }

    iconv_t cd = iconv_open(toCode, fromCode);
    if (cd == (iconv_t)-1) {
        if (!silent)
            fprintf(stderr, "iconv: unsupported conversion %s -> %s\n", fromCode, toCode);
        return 1;
    }

    int status = 0;
    if (i >= argc) {
        status = convertStream(cd, stdin, omitInvalid, silent);
    } else {
        for (; i < argc; ++i) {
            FILE* f = strcmp(argv[i], "-") == 0 ? stdin : fopen(argv[i], "rb");
            if (f == NULL) {
                if (!silent)
                    fprintf(stderr, "iconv: cannot open %s\n", argv[i]);
                status = 1;
                continue;
            }
            if (convertStream(cd, f, omitInvalid, silent) != 0)
                status = 1;
            if (f != stdin)
                (void)fclose(f);
        }
    }
    (void)iconv_close(cd);
    return status;
}
