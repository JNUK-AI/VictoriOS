/* First-party FreeBSD mdoc(7) formatter (`nroff`) for VictoriOS man pages.
   Buffers the complete rendered page and flushes once so pagers such as
   pagers (which enable O_NONBLOCK on stdin) never truncate output. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define MAX_LINE 1024
#define MAX_TOKS 32
#define MAX_PARA 4096
#define MAX_PAGE 65536
#define WRAP_COL 72

typedef struct {
    char date[64];
    char title[64];
    char section[16];
    char os[64];
    char docName[64];
    char curSec[64];
    int headerPrinted;
    int inLiteral;
    int inTagList;
    int needSpace;
    char para[MAX_PARA];
    size_t paraLen;
    char paraIndent[24];
} MdocState;

static char g_pageBuf[MAX_PAGE];
static size_t g_pageLen = 0U;

static void pageAppend(const char* s)
{
    const size_t len = strlen(s);
    const size_t room = MAX_PAGE > g_pageLen + 1U ? MAX_PAGE - g_pageLen - 1U : 0U;
    const size_t n = len < room ? len : room;
    memcpy(g_pageBuf + g_pageLen, s, n);
    g_pageLen += n;
    g_pageBuf[g_pageLen] = '\0';
}

static void pageAppendChar(char c)
{
    if (g_pageLen + 1U < MAX_PAGE) {
        g_pageBuf[g_pageLen++] = c;
        g_pageBuf[g_pageLen] = '\0';
    }
}

static void pagePrintf(const char* fmt, ...)
{
    char tmp[1024];
    va_list args;
    va_start(args, fmt);
    (void)vsnprintf(tmp, sizeof(tmp), fmt, args);
    va_end(args);
    pageAppend(tmp);
}

static int isPunctTok(const char* t)
{
    return (t[1] == '\0')
        && (t[0] == '.' || t[0] == ',' || t[0] == ';' || t[0] == ':' || t[0] == ')' || t[0] == ']');
}

static int isInlineMacro(const char* t)
{
    static const char* const kMacros[] = {
        "Nm", "Nd", "Op", "Fl", "Ar", "Cm", "Ic", "Dv", "Ev", "Pa",
        "Sq", "Dq", "Pq", "Xr", "Ns", "No", "St", NULL
    };
    for (int i = 0; kMacros[i] != NULL; ++i) {
        if (strcmp(t, kMacros[i]) == 0)
            return 1;
    }
    return 0;
}

static size_t splitTokens(char* s, char* toks[MAX_TOKS])
{
    size_t n = 0U;
    char* p = s;
    while (*p != '\0' && n < MAX_TOKS) {
        while (*p == ' ' || *p == '\t')
            ++p;
        if (*p == '\0')
            break;
        if (*p == '"') {
            ++p;
            toks[n++] = p;
            while (*p != '\0' && *p != '"')
                ++p;
            if (*p == '"')
                *p++ = '\0';
        } else {
            toks[n++] = p;
            while (*p != '\0' && *p != ' ' && *p != '\t')
                ++p;
            if (*p != '\0')
                *p++ = '\0';
        }
    }
    return n;
}

static void bufAppend(char* out, size_t cap, size_t* pos, const char* s)
{
    const size_t len = strlen(s);
    const size_t room = cap > *pos + 1U ? cap - *pos - 1U : 0U;
    const size_t n = len < room ? len : room;
    memcpy(out + *pos, s, n);
    *pos += n;
    out[*pos] = '\0';
}

static void flushPara(MdocState* st)
{
    if (st->paraLen == 0U)
        return;

    const char* indent = st->paraIndent[0] != '\0' ? st->paraIndent : "     ";
    const size_t indentLen = strlen(indent);
    const size_t maxWidth = WRAP_COL > indentLen + 10U ? WRAP_COL - indentLen : 40U;

    const char* p = st->para;
    while (*p != '\0') {
        while (*p == ' ')
            ++p;
        if (*p == '\0')
            break;

        const char* lineStart = p;
        const char* lastBreak = NULL;
        size_t col = 0U;
        while (*p != '\0' && col < maxWidth) {
            if (*p == ' ')
                lastBreak = p;
            ++p;
            ++col;
        }
        size_t lineLen = (size_t)(p - lineStart);
        if (*p != '\0' && *p != ' ' && lastBreak != NULL) {
            lineLen = (size_t)(lastBreak - lineStart);
            p = lastBreak + 1;
        }
        pageAppend(indent);
        for (size_t i = 0U; i < lineLen; ++i)
            pageAppendChar(lineStart[i]);
        pageAppendChar('\n');
    }

    st->para[0] = '\0';
    st->paraLen = 0U;
}

static void paraAppendText(MdocState* st, const char* text, const char* indent)
{
    if (text == NULL || text[0] == '\0')
        return;
    if (st->paraLen == 0U) {
        strncpy(st->paraIndent, indent, sizeof(st->paraIndent) - 1U);
        st->paraIndent[sizeof(st->paraIndent) - 1U] = '\0';
    }
    const char* t = text;
    while (*t == ' ')
        ++t;
    if (*t == '\0')
        return;
    if (st->paraLen > 0U && !isPunctTok(t))
        bufAppend(st->para, sizeof(st->para), &st->paraLen, " ");
    bufAppend(st->para, sizeof(st->para), &st->paraLen, t);
}

static void formatInlineMacro(
    MdocState* st, const char* macro, char* toks[MAX_TOKS], size_t nTok, size_t* idx,
    char* out, size_t cap, size_t* pos, int* noSpaceNext)
{
    char tmp[128];
    if (strcmp(macro, "Ns") == 0) {
        *noSpaceNext = 1;
        return;
    }
    if (strcmp(macro, "No") == 0) {
        while (*idx < nTok && !isInlineMacro(toks[*idx])) {
            const char* t = toks[(*idx)++];
            if (!*noSpaceNext && *pos > 0U && !isPunctTok(t))
                bufAppend(out, cap, pos, " ");
            bufAppend(out, cap, pos, t);
            *noSpaceNext = 0;
        }
        return;
    }
    if (strcmp(macro, "St") == 0) {
        if (*idx < nTok) {
            const char* std = toks[(*idx)++];
            if (!*noSpaceNext && *pos > 0U)
                bufAppend(out, cap, pos, " ");
            if (strcmp(std, "-p1003.1-2024") == 0)
                bufAppend(out, cap, pos, "IEEE Std 1003.1-2024");
            else if (strcmp(std, "-p1003.1-2008") == 0)
                bufAppend(out, cap, pos, "IEEE Std 1003.1-2008");
            else
                bufAppend(out, cap, pos, std);
            *noSpaceNext = 0;
        }
        return;
    }
    if (strcmp(macro, "Nm") == 0) {
        const char* name = (*idx < nTok && !isInlineMacro(toks[*idx]) && !isPunctTok(toks[*idx]))
            ? toks[(*idx)++]
            : st->docName;
        if (st->docName[0] == '\0' && name[0] != '\0') {
            strncpy(st->docName, name, sizeof(st->docName) - 1U);
            st->docName[sizeof(st->docName) - 1U] = '\0';
        }
        if (!*noSpaceNext && *pos > 0U)
            bufAppend(out, cap, pos, " ");
        bufAppend(out, cap, pos, name);
        *noSpaceNext = 0;
        return;
    }
    if (strcmp(macro, "Nd") == 0) {
        bufAppend(out, cap, pos, " --");
        *noSpaceNext = 0;
        return;
    }
    if (strcmp(macro, "Op") == 0) {
        if (!*noSpaceNext && *pos > 0U)
            bufAppend(out, cap, pos, " ");
        bufAppend(out, cap, pos, "[");
        *noSpaceNext = 1;
        while (*idx < nTok) {
            const char* t = toks[(*idx)++];
            if (strcmp(t, "Ns") == 0) {
                *noSpaceNext = 1;
            } else if (isInlineMacro(t)) {
                formatInlineMacro(st, t, toks, nTok, idx, out, cap, pos, noSpaceNext);
            } else {
                if (!*noSpaceNext && !isPunctTok(t))
                    bufAppend(out, cap, pos, " ");
                bufAppend(out, cap, pos, t);
                *noSpaceNext = 0;
            }
        }
        bufAppend(out, cap, pos, "]");
        *noSpaceNext = 0;
        return;
    }
    if (strcmp(macro, "Fl") == 0) {
        if (!*noSpaceNext && *pos > 0U)
            bufAppend(out, cap, pos, " ");
        bufAppend(out, cap, pos, "-");
        if (*idx < nTok && !isInlineMacro(toks[*idx]) && !isPunctTok(toks[*idx]))
            bufAppend(out, cap, pos, toks[(*idx)++]);
        *noSpaceNext = 0;
        return;
    }
    if (strcmp(macro, "Xr") == 0 && *idx < nTok) {
        const char* name = toks[(*idx)++];
        const char* sec = (*idx < nTok && !isInlineMacro(toks[*idx]) && !isPunctTok(toks[*idx]))
            ? toks[(*idx)++]
            : "";
        if (!*noSpaceNext && *pos > 0U)
            bufAppend(out, cap, pos, " ");
        snprintf(tmp, sizeof(tmp), sec[0] != '\0' ? "%s(%s)" : "%s", name, sec);
        bufAppend(out, cap, pos, tmp);
        *noSpaceNext = 0;
        return;
    }
    if (strcmp(macro, "Sq") == 0 || strcmp(macro, "Dq") == 0 || strcmp(macro, "Pq") == 0) {
        const char* open = (macro[0] == 'S') ? "'" : ((macro[0] == 'D') ? "\"" : "(");
        const char* close = (macro[0] == 'S') ? "'" : ((macro[0] == 'D') ? "\"" : ")");
        const char* trailing = NULL;
        if (!*noSpaceNext && *pos > 0U)
            bufAppend(out, cap, pos, " ");
        bufAppend(out, cap, pos, open);
        int innerNoSpace = 1;
        while (*idx < nTok) {
            const char* t = toks[(*idx)++];
            if (isPunctTok(t)) {
                trailing = t;
                break;
            }
            if (isInlineMacro(t)) {
                formatInlineMacro(st, t, toks, nTok, idx, out, cap, pos, &innerNoSpace);
            } else {
                if (!innerNoSpace)
                    bufAppend(out, cap, pos, " ");
                if (strcmp(t, "\\en") == 0)
                    bufAppend(out, cap, pos, "\\n");
                else if (strcmp(t, "\\et") == 0)
                    bufAppend(out, cap, pos, "\\t");
                else if (strcmp(t, "\\er") == 0)
                    bufAppend(out, cap, pos, "\\r");
                else if (strcmp(t, "\\e\\e") == 0)
                    bufAppend(out, cap, pos, "\\\\");
                else
                    bufAppend(out, cap, pos, t);
                innerNoSpace = 0;
            }
        }
        bufAppend(out, cap, pos, close);
        if (trailing != NULL)
            bufAppend(out, cap, pos, trailing);
        *noSpaceNext = 0;
        return;
    }
    if (*idx < nTok && !isInlineMacro(toks[*idx]) && !isPunctTok(toks[*idx])) {
        if (!*noSpaceNext && *pos > 0U)
            bufAppend(out, cap, pos, " ");
        bufAppend(out, cap, pos, toks[(*idx)++]);
        *noSpaceNext = 0;
    }
}

static void renderInlineLine(
    MdocState* st, const char* macro, char* toks[MAX_TOKS], size_t nTok,
    char* out, size_t outCap)
{
    size_t pos = 0U;
    out[0] = '\0';
    size_t idx = 0U;
    int noSpaceNext = 1;

    if (macro != NULL)
        formatInlineMacro(st, macro, toks, nTok, &idx, out, outCap, &pos, &noSpaceNext);
    while (idx < nTok) {
        const char* t = toks[idx++];
        if (isInlineMacro(t)) {
            formatInlineMacro(st, t, toks, nTok, &idx, out, outCap, &pos, &noSpaceNext);
        } else {
            if (!noSpaceNext && pos > 0U && !isPunctTok(t))
                bufAppend(out, outCap, &pos, " ");
            bufAppend(out, outCap, &pos, t);
            noSpaceNext = 0;
        }
    }
}

static void printHeader(MdocState* st)
{
    if (st->headerPrinted)
        return;
    st->headerPrinted = 1;
    pagePrintf("%s(%s)%16s%s\n\n",
        st->title[0] != '\0' ? st->title : st->docName,
        st->section[0] != '\0' ? st->section : "1",
        " ",
        "General Commands Manual");
}

static void formatStream(FILE* f)
{
    MdocState st;
    memset(&st, 0, sizeof(st));
    char line[MAX_LINE];
    char rendered[MAX_LINE];
    char* toks[MAX_TOKS];

    while (fgets(line, (int)sizeof(line), f) != NULL) {
        size_t len = strlen(line);
        while (len > 0U && (line[len - 1U] == '\n' || line[len - 1U] == '\r'))
            line[--len] = '\0';

        if (st.inLiteral) {
            if (strncmp(line, ".Ed", 3U) == 0) {
                st.inLiteral = 0;
                continue;
            }
            pagePrintf("       %s\n", line);
            continue;
        }

        if (line[0] != '.') {
            if (len > 0U)
                paraAppendText(&st, line, st.inTagList ? "             " : "     ");
            continue;
        }

        const size_t nTok = splitTokens(line + 1, toks);
        if (nTok == 0U)
            continue;
        const char* cmd = toks[0];
        char** args = toks + 1;
        const size_t nArgs = nTok - 1U;

        if (strcmp(cmd, "Dd") == 0) {
            size_t p = 0U;
            st.date[0] = '\0';
            for (size_t i = 0U; i < nArgs; ++i) {
                if (i > 0U)
                    bufAppend(st.date, sizeof(st.date), &p, " ");
                bufAppend(st.date, sizeof(st.date), &p, args[i]);
            }
        } else if (strcmp(cmd, "Dt") == 0) {
            if (nArgs >= 1U)
                strncpy(st.title, args[0], sizeof(st.title) - 1U);
            if (nArgs >= 2U)
                strncpy(st.section, args[1], sizeof(st.section) - 1U);
        } else if (strcmp(cmd, "Os") == 0) {
            if (nArgs >= 1U)
                strncpy(st.os, args[0], sizeof(st.os) - 1U);
        } else if (strcmp(cmd, "Sh") == 0) {
            flushPara(&st);
            printHeader(&st);
            if (st.needSpace)
                pageAppendChar('\n');
            st.needSpace = 1;
            st.inTagList = 0;
            size_t p = 0U;
            st.curSec[0] = '\0';
            for (size_t i = 0U; i < nArgs; ++i) {
                if (i > 0U)
                    bufAppend(st.curSec, sizeof(st.curSec), &p, " ");
                bufAppend(st.curSec, sizeof(st.curSec), &p, args[i]);
            }
            pagePrintf("%s\n", st.curSec);
        } else if (strcmp(cmd, "Pp") == 0) {
            flushPara(&st);
            pageAppendChar('\n');
        } else if (strcmp(cmd, "Bl") == 0) {
            flushPara(&st);
            st.inTagList = 1;
        } else if (strcmp(cmd, "El") == 0) {
            flushPara(&st);
            st.inTagList = 0;
        } else if (strcmp(cmd, "It") == 0) {
            flushPara(&st);
            renderInlineLine(&st, NULL, args, nArgs, rendered, sizeof(rendered));
            if (rendered[0] != '\0')
                pagePrintf("     %s\n", rendered);
        } else if (strcmp(cmd, "Bd") == 0) {
            flushPara(&st);
            st.inLiteral = 1;
        } else if (strcmp(cmd, "Ed") == 0) {
            st.inLiteral = 0;
        } else if (strcmp(cmd, "Ex") == 0) {
            flushPara(&st);
            pagePrintf("     The %s utility exits 0 on success, and >0 if an error occurs.\n",
                st.docName[0] != '\0' ? st.docName : st.title);
        } else if (strcmp(cmd, "ll") == 0 || strcmp(cmd, "nr") == 0
            || strcmp(cmd, "pl") == 0 || strcmp(cmd, "\\\"") == 0) {
            continue;
        } else if (isInlineMacro(cmd)) {
            if (strcmp(st.curSec, "SYNOPSIS") == 0 && strcmp(cmd, "Nm") == 0 && st.paraLen > 0U)
                flushPara(&st);
            renderInlineLine(&st, cmd, args, nArgs, rendered, sizeof(rendered));
            paraAppendText(&st, rendered, st.inTagList ? "             " : "     ");
        }
    }

    flushPara(&st);
    if (st.headerPrinted) {
        pagePrintf("\n%s%16s%s\n",
            st.os[0] != '\0' ? st.os : "VictoriOS",
            " ",
            st.date[0] != '\0' ? st.date : "");
    }
}

int main(int argc, char** argv)
{
    int fileIdx = 1;
    while (fileIdx < argc && argv[fileIdx][0] == '-' && argv[fileIdx][1] != '\0')
        ++fileIdx;

    if (fileIdx >= argc) {
        formatStream(stdin);
    } else {
        for (int i = fileIdx; i < argc; ++i) {
            FILE* f = strcmp(argv[i], "-") == 0 ? stdin : fopen(argv[i], "r");
            if (f == NULL) {
                fprintf(stderr, "nroff: cannot open %s\n", argv[i]);
                return 1;
            }
            formatStream(f);
            if (f != stdin)
                (void)fclose(f);
        }
    }

    if (g_pageLen > 0U) {
        (void)fwrite(g_pageBuf, 1U, g_pageLen, stdout);
        (void)fflush(stdout);
    }
    return 0;
}
