/* First-party POSIX.1-2024 gencat utility compiling message catalog sources
   into normalized `$set N` / `<id> <text>` format read by catopen()/catgets(). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_ENTRIES 256
#define MAX_TEXT 256

typedef struct {
    int setId;
    int msgId;
    int used;
    char text[MAX_TEXT];
} MsgEntry;

static MsgEntry g_entries[MAX_ENTRIES];
static size_t g_entryCount = 0U;

static void deleteSet(int setId)
{
    for (size_t i = 0U; i < g_entryCount; ++i) {
        if (g_entries[i].used && g_entries[i].setId == setId)
            g_entries[i].used = 0;
    }
}

static void putMessage(int setId, int msgId, const char* text)
{
    for (size_t i = 0U; i < g_entryCount; ++i) {
        if (g_entries[i].used && g_entries[i].setId == setId && g_entries[i].msgId == msgId) {
            strncpy(g_entries[i].text, text, MAX_TEXT - 1U);
            g_entries[i].text[MAX_TEXT - 1U] = '\0';
            return;
        }
    }
    if (g_entryCount < MAX_ENTRIES) {
        MsgEntry* e = &g_entries[g_entryCount++];
        e->setId = setId;
        e->msgId = msgId;
        e->used = 1;
        strncpy(e->text, text, MAX_TEXT - 1U);
        e->text[MAX_TEXT - 1U] = '\0';
    }
}

static void processSource(FILE* in)
{
    char line[512];
    int curSet = 1;
    char quoteChar = '\0';

    while (fgets(line, (int)sizeof(line), in) != NULL) {
        size_t len = strlen(line);
        while (len > 0U && (line[len - 1U] == '\n' || line[len - 1U] == '\r'))
            line[--len] = '\0';

        char* p = line;
        while (*p == ' ' || *p == '\t')
            ++p;
        if (*p == '\0')
            continue;

        if (*p == '$') {
            ++p;
            if (strncmp(p, "set", 3U) == 0 && (p[3] == ' ' || p[3] == '\t' || p[3] == '\0')) {
                curSet = atoi(p + 3);
            } else if (strncmp(p, "delset", 6U) == 0
                && (p[6] == ' ' || p[6] == '\t' || p[6] == '\0')) {
                deleteSet(atoi(p + 6));
            } else if (strncmp(p, "quote", 5U) == 0
                && (p[5] == ' ' || p[5] == '\t' || p[5] == '\0')) {
                p += 5;
                while (*p == ' ' || *p == '\t')
                    ++p;
                quoteChar = *p;
            }
            continue;
        }

        if (*p >= '0' && *p <= '9') {
            char* end = NULL;
            const int msgId = (int)strtol(p, &end, 10);
            p = end;
            if (*p == ' ' || *p == '\t')
                ++p;
            if (quoteChar != '\0' && *p == quoteChar) {
                ++p;
                char* q = p;
                while (*q != '\0' && *q != quoteChar)
                    ++q;
                *q = '\0';
            }
            putMessage(curSet, msgId, p);
        }
    }
}

int main(int argc, char** argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: gencat catfile msgfile...\n");
        return 1;
    }

    const char* outFile = argv[1];
    for (int i = 2; i < argc; ++i) {
        FILE* in = strcmp(argv[i], "-") == 0 ? stdin : fopen(argv[i], "r");
        if (in == NULL) {
            fprintf(stderr, "gencat: cannot open %s\n", argv[i]);
            return 1;
        }
        processSource(in);
        if (in != stdin)
            (void)fclose(in);
    }

    FILE* out = fopen(outFile, "w");
    if (out == NULL) {
        fprintf(stderr, "gencat: cannot create %s\n", outFile);
        return 1;
    }
    int lastSet = -1;
    for (size_t i = 0U; i < g_entryCount; ++i) {
        if (!g_entries[i].used)
            continue;
        if (g_entries[i].setId != lastSet) {
            fprintf(out, "$set %d\n", g_entries[i].setId);
            lastSet = g_entries[i].setId;
        }
        fprintf(out, "%d %s\n", g_entries[i].msgId, g_entries[i].text);
    }
    (void)fclose(out);
    return 0;
}
