/* First-party POSIX.1-2024 pax archive utility (ustar and pax formats). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static uint32_t headerChecksum(const uint8_t hdr[512])
{
    uint32_t sum = 0U;
    for (size_t i = 0U; i < 512U; ++i)
        sum += (i >= 148U && i < 156U) ? (uint32_t)' ' : (uint32_t)hdr[i];
    return sum;
}

static uint64_t parseOctal(const char* field, size_t len)
{
    uint64_t val = 0ULL;
    size_t i     = 0U;
    while (i < len && (field[i] == ' ' || field[i] == '\0'))
        ++i;
    while (i < len && field[i] >= '0' && field[i] <= '7') {
        val = (val << 3U) | (uint64_t)(field[i] - '0');
        ++i;
    }
    return val;
}

static void writeOctal(char* field, size_t len, uint64_t val)
{
    field[len - 1U] = '\0';
    for (size_t i = len - 1U; i > 0U; --i) {
        field[i - 1U] = (char)('0' + (val & 7ULL));
        val >>= 3U;
    }
}

static void applySubst(const char* src, const char* pat, const char* rep, int global, char* out, size_t cap)
{
    if (pat == NULL || pat[0] == '\0') {
        strncpy(out, src, cap - 1U);
        out[cap - 1U] = '\0';
        return;
    }
    const size_t slen = strlen(src);
    const size_t plen = strlen(pat);
    const size_t rlen = strlen(rep);
    size_t i          = 0U;
    size_t w          = 0U;
    int replaced      = 0;
    while (i < slen && w + 1U < cap) {
        if ((!replaced || global) && i + plen <= slen && strncmp(src + i, pat, plen) == 0) {
            for (size_t j = 0U; j < rlen && w + 1U < cap; ++j)
                out[w++] = rep[j];
            i += plen;
            replaced = 1;
        } else {
            out[w++] = src[i++];
        }
    }
    out[w] = '\0';
}

static int parseSubstSpec(const char* spec, char* pat, char* rep, int* global)
{
    if (spec == NULL || spec[0] == '\0')
        return -1;
    const char sep  = spec[0];
    const char* p1  = spec + 1;
    const char* mid = strchr(p1, sep);
    if (mid == NULL)
        return -1;
    const char* p2  = mid + 1;
    const char* end = strchr(p2, sep);
    if (end == NULL)
        return -1;
    const size_t pl = (size_t)(mid - p1);
    const size_t rl = (size_t)(end - p2);
    if (pl >= 128U || rl >= 128U)
        return -1;
    memcpy(pat, p1, pl);
    pat[pl] = '\0';
    memcpy(rep, p2, rl);
    rep[rl] = '\0';
    *global = strchr(end + 1, 'g') != NULL;
    return 0;
}

static int writeEntry(FILE* out, const char* path, const char* arcName, int paxFmt)
{
    struct stat st;
    if (stat(path, &st) != 0) {
        fprintf(stderr, "pax: cannot stat %s\n", path);
        return 1;
    }
    const int isDir     = S_ISDIR(st.st_mode);
    const uint64_t size = isDir ? 0ULL : (uint64_t)st.st_size;

    if (paxFmt) {
        char paxRec[256];
        const int rlen = snprintf(paxRec, sizeof(paxRec), "0 path=%s\n", arcName);
        if (rlen > 0) {
            uint8_t xhdr[512];
            memset(xhdr, 0, sizeof(xhdr));
            strncpy((char*)xhdr, "PaxHeaders/x", 100U);
            writeOctal((char*)xhdr + 100U, 8U, 0644ULL);
            writeOctal((char*)xhdr + 108U, 8U, 0ULL);
            writeOctal((char*)xhdr + 116U, 8U, 0ULL);
            writeOctal((char*)xhdr + 124U, 12U, (uint64_t)rlen);
            writeOctal((char*)xhdr + 136U, 12U, 0ULL);
            xhdr[156] = 'x';
            memcpy(xhdr + 257U, "ustar", 6U);
            memcpy(xhdr + 263U, "00", 2U);
            writeOctal((char*)xhdr + 148U, 8U, headerChecksum(xhdr));
            (void)fwrite(xhdr, 1U, 512U, out);
            uint8_t pad[512];
            memset(pad, 0, sizeof(pad));
            memcpy(pad, paxRec, (size_t)rlen);
            (void)fwrite(pad, 1U, 512U, out);
        }
    }

    uint8_t hdr[512];
    memset(hdr, 0, sizeof(hdr));
    strncpy((char*)hdr, arcName, 99U);
    writeOctal((char*)hdr + 100U, 8U, (uint64_t)(st.st_mode & 07777U));
    writeOctal((char*)hdr + 108U, 8U, (uint64_t)st.st_uid);
    writeOctal((char*)hdr + 116U, 8U, (uint64_t)st.st_gid);
    writeOctal((char*)hdr + 124U, 12U, size);
    writeOctal((char*)hdr + 136U, 12U, (uint64_t)st.st_mtime);
    hdr[156] = isDir ? '5' : '0';
    memcpy(hdr + 257U, "ustar", 6U);
    memcpy(hdr + 263U, "00", 2U);
    writeOctal((char*)hdr + 148U, 8U, headerChecksum(hdr));
    (void)fwrite(hdr, 1U, 512U, out);

    if (!isDir && size > 0ULL) {
        FILE* in = fopen(path, "rb");
        if (in == NULL) {
            fprintf(stderr, "pax: cannot open %s\n", path);
            return 1;
        }
        uint8_t buf[512];
        uint64_t rem = size;
        while (rem > 0ULL) {
            memset(buf, 0, sizeof(buf));
            const size_t want = rem < 512ULL ? (size_t)rem : 512U;
            const size_t got  = fread(buf, 1U, want, in);
            if (got == 0U)
                break;
            (void)fwrite(buf, 1U, 512U, out);
            rem -= got;
        }
        (void)fclose(in);
    }
    return 0;
}

static int isSafeExtractPath(const char* p)
{
    if (p == NULL || p[0] == '\0' || p[0] == '/')
        return 0;
    if (strcmp(p, "..") == 0 || strncmp(p, "../", 3U) == 0 || strstr(p, "/../") != NULL)
        return 0;
    const size_t len = strlen(p);
    if (len >= 3U && strcmp(p + len - 3U, "/..") == 0)
        return 0;
    return 1;
}

static int skipArchiveBlocks(FILE* in, uint64_t blocks)
{
    uint8_t discard[512];
    for (uint64_t b = 0ULL; b < blocks; ++b) {
        if (fread(discard, 1U, 512U, in) != 512U)
            return -1;
    }
    return 0;
}

static int readOrList(FILE* in, int extract, int verbose, const char* pat, const char* rep, int global)
{
    uint8_t hdr[512];
    char nextPaxPath[256] = "";
    int status            = 0;
    while (fread(hdr, 1U, 512U, in) == 512U) {
        int allZero = 1;
        for (size_t i = 0U; i < 512U; ++i) {
            if (hdr[i] != 0U) {
                allZero = 0;
                break;
            }
        }
        if (allZero)
            break;

        const uint64_t expectedSum = parseOctal((const char*)hdr + 148U, 8U);
        if ((uint64_t)headerChecksum(hdr) != expectedSum) {
            fprintf(stderr, "pax: invalid header checksum\n");
            return 1;
        }

        const uint64_t size   = parseOctal((const char*)hdr + 124U, 12U);
        const char type       = (char)hdr[156];
        const uint64_t blocks = (size + 511ULL) / 512ULL;

        if (type == 'x') {
            uint8_t buf[513];
            buf[512] = '\0';
            for (uint64_t b = 0ULL; b < blocks; ++b) {
                if (fread(buf, 1U, 512U, in) != 512U)
                    break;
                if (b == 0ULL) {
                    const char* kp = strstr((const char*)buf, "path=");
                    if (kp != NULL) {
                        kp += 5;
                        size_t n = 0U;
                        while (kp[n] != '\0' && kp[n] != '\n' && n + 1U < sizeof(nextPaxPath)) {
                            nextPaxPath[n] = kp[n];
                            ++n;
                        }
                        nextPaxPath[n] = '\0';
                    }
                }
            }
            continue;
        }

        char name[256];
        if (nextPaxPath[0] != '\0') {
            strncpy(name, nextPaxPath, sizeof(name) - 1U);
            name[sizeof(name) - 1U] = '\0';
            nextPaxPath[0]          = '\0';
        } else {
            strncpy(name, (const char*)hdr, 100U);
            name[100] = '\0';
        }

        char target[256];
        applySubst(name, pat, rep, global, target, sizeof(target));
        if (verbose)
            printf("%s (%llu bytes)\n", target, (unsigned long long)size);
        else if (!extract)
            puts(target);

        if (extract && (!isSafeExtractPath(target) || (type != '0' && type != '\0' && type != '5'))) {
            fprintf(stderr, "pax: refusing unsafe entry '%s'\n", target);
            status = 1;
            if (skipArchiveBlocks(in, blocks) != 0)
                break;
            continue;
        }

        if (extract && type == '5') {
            (void)mkdir(target, 0755);
            continue;
        }

        FILE* out = extract ? fopen(target, "wb") : NULL;
        uint8_t buf[512];
        uint64_t rem = size;
        for (uint64_t b = 0ULL; b < blocks; ++b) {
            if (fread(buf, 1U, 512U, in) != 512U)
                break;
            if (out != NULL && rem > 0ULL) {
                const size_t w = rem < 512ULL ? (size_t)rem : 512U;
                (void)fwrite(buf, 1U, w, out);
                rem -= w;
            }
        }
        if (out != NULL)
            (void)fclose(out);
    }
    return status;
}

int main(int argc, char** argv)
{
    int modeRead        = 0;
    int modeWrite       = 0;
    int verbose         = 0;
    int paxFmt          = 0;
    const char* arcFile = NULL;
    char pat[128]       = "";
    char rep[128]       = "";
    int global          = 0;
    int i               = 1;

    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (strcmp(argv[i], "-r") == 0)
            modeRead = 1;
        else if (strcmp(argv[i], "-w") == 0)
            modeWrite = 1;
        else if (strcmp(argv[i], "-v") == 0)
            verbose = 1;
        else if (strcmp(argv[i], "-rw") == 0 || strcmp(argv[i], "-wr") == 0) {
            modeRead  = 1;
            modeWrite = 1;
        } else if (strcmp(argv[i], "-f") == 0 && i + 1 < argc)
            arcFile = argv[++i];
        else if (strcmp(argv[i], "-x") == 0 && i + 1 < argc) {
            ++i;
            paxFmt = strcmp(argv[i], "pax") == 0;
        } else if (strcmp(argv[i], "-p") == 0 && i + 1 < argc) {
            ++i;
        } else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
            if (parseSubstSpec(argv[++i], pat, rep, &global) != 0) {
                fprintf(stderr, "pax: invalid -s specification\n");
                return 1;
            }
        } else {
            fprintf(
                stderr, "usage: pax [-rwv] [-f archive] [-x ustar|pax] [-p opts] [-s /old/new/[g]] [pattern ...]\n");
            return 1;
        }
        ++i;
    }

    if (modeRead && modeWrite) {
        if (i + 1 >= argc) {
            fprintf(stderr, "pax: copy mode requires source and destination directory\n");
            return 1;
        }
        const char* dstDir = argv[argc - 1];
        (void)mkdir(dstDir, 0755);
        for (int k = i; k < argc - 1; ++k) {
            char dstPath[256];
            const char* base = strrchr(argv[k], '/');
            base             = base != NULL ? base + 1 : argv[k];
            snprintf(dstPath, sizeof(dstPath), "%s/%s", dstDir, base);
            FILE* in  = fopen(argv[k], "rb");
            FILE* out = in != NULL ? fopen(dstPath, "wb") : NULL;
            if (in == NULL || out == NULL) {
                if (in != NULL)
                    (void)fclose(in);
                return 1;
            }
            char buf[4096];
            size_t n;
            while ((n = fread(buf, 1U, sizeof(buf), in)) > 0U)
                (void)fwrite(buf, 1U, n, out);
            (void)fclose(in);
            (void)fclose(out);
            if (verbose)
                puts(dstPath);
        }
        return 0;
    }

    if (modeWrite) {
        FILE* out = (arcFile != NULL && strcmp(arcFile, "-") != 0) ? fopen(arcFile, "wb") : stdout;
        if (out == NULL) {
            fprintf(stderr, "pax: cannot create archive %s\n", arcFile);
            return 1;
        }
        int status = 0;
        for (; i < argc; ++i) {
            char arcName[256];
            applySubst(argv[i], pat, rep, global, arcName, sizeof(arcName));
            if (writeEntry(out, argv[i], arcName, paxFmt) != 0)
                status = 1;
            else if (verbose)
                puts(arcName);
        }
        uint8_t trailer[1024];
        memset(trailer, 0, sizeof(trailer));
        (void)fwrite(trailer, 1U, sizeof(trailer), out);
        if (out != stdout)
            (void)fclose(out);
        return status;
    }

    FILE* in = (arcFile != NULL && strcmp(arcFile, "-") != 0) ? fopen(arcFile, "rb") : stdin;
    if (in == NULL) {
        fprintf(stderr, "pax: cannot open archive %s\n", arcFile);
        return 1;
    }
    const int rc = readOrList(in, modeRead, verbose, pat, rep, global);
    if (in != stdin)
        (void)fclose(in);
    return rc;
}
