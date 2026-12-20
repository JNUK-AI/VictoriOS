/* Sovereign multi-call POSIX.1-2024 base XCU dispatcher. */
#include "xcu.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    const char* name;
    XcuMainFn fn;
} XcuEntry;

static const XcuEntry kXcuTable[] = {
    { "[", xcu_test },
    { "awk", xcu_awk },
    { "basename", xcu_basename },
    { "bc", xcu_bc },
    { "cat", xcu_cat },
    { "chgrp", xcu_chgrp },
    { "chmod", xcu_chmod },
    { "chown", xcu_chown },
    { "cksum", xcu_cksum },
    { "cmp", xcu_cmp },
    { "comm", xcu_comm },
    { "cp", xcu_cp },
    { "cut", xcu_cut },
    { "date", xcu_date },
    { "dd", xcu_dd },
    { "df", xcu_df },
    { "diff", xcu_diff },
    { "dirname", xcu_dirname },
    { "du", xcu_du },
    { "echo", xcu_echo },
    { "ed", xcu_ed },
    { "env", xcu_env },
    { "expand", xcu_expand },
    { "expr", xcu_expr },
    { "false", xcu_false },
    { "file", xcu_file },
    { "find", xcu_find },
    { "fold", xcu_fold },
    { "gencat", xcu_gencat },
    { "getconf", xcu_getconf },
    { "gettext", xcu_gettext },
    { "grep", xcu_grep },
    { "head", xcu_head },
    { "iconv", xcu_iconv },
    { "id", xcu_id },
    { "join", xcu_join },
    { "kill", xcu_kill },
    { "link", xcu_link },
    { "ln", xcu_ln },
    { "locale", xcu_locale },
    { "localedef", xcu_localedef },
    { "logger", xcu_logger },
    { "logname", xcu_logname },
    { "lp", xcu_lp },
    { "ls", xcu_ls },
    { "m4", xcu_m4 },
    { "man", xcu_man },
    { "mkdir", xcu_mkdir },
    { "mkfifo", xcu_mkfifo },
    { "more", xcu_more },
    { "mv", xcu_mv },
    { "ngettext", xcu_ngettext },
    { "nohup", xcu_nohup },
    { "nroff", xcu_nroff },
    { "od", xcu_od },
    { "paste", xcu_paste },
    { "patch", xcu_patch },
    { "pathchk", xcu_pathchk },
    { "pax", xcu_pax },
    { "pr", xcu_pr },
    { "printf", xcu_printf },
    { "ps", xcu_ps },
    { "pwd", xcu_pwd },
    { "readlink", xcu_readlink },
    { "realpath", xcu_realpath },
    { "rm", xcu_rm },
    { "rmdir", xcu_rmdir },
    { "sed", xcu_sed },
    { "sh", xcu_sh },
    { "sleep", xcu_sleep },
    { "sort", xcu_sort },
    { "split", xcu_split },
    { "stty", xcu_stty },
    { "tail", xcu_tail },
    { "tee", xcu_tee },
    { "test", xcu_test },
    { "time", xcu_time },
    { "touch", xcu_touch },
    { "tr", xcu_tr },
    { "true", xcu_true },
    { "tsort", xcu_tsort },
    { "tty", xcu_tty },
    { "uname", xcu_uname },
    { "unexpand", xcu_unexpand },
    { "uniq", xcu_uniq },
    { "unlink", xcu_unlink },
    { "wc", xcu_wc },
    { "who", xcu_who },
    { "xargs", xcu_xargs },
};

static const size_t kXcuCount = sizeof(kXcuTable) / sizeof(kXcuTable[0]);

XcuMainFn xcu_lookup(const char* name)
{
    if (name == NULL || name[0] == '\0')
        return NULL;
    for (size_t i = 0U; i < kXcuCount; ++i) {
        if (strcmp(kXcuTable[i].name, name) == 0)
            return kXcuTable[i].fn;
    }
    return NULL;
}

static const char* xcu_basename_simple(const char* path)
{
    if (path == NULL)
        return "xcu";
    const char* slash = strrchr(path, '/');
    return slash != NULL ? slash + 1 : path;
}

int main(int argc, char** argv)
{
    const char* name = (argc > 0 && argv[0] != NULL) ? xcu_basename_simple(argv[0]) : "xcu";
    int argOffset = 0;

    if (strcmp(name, "xcu") == 0) {
        if (argc < 2) {
            fprintf(stderr, "usage: xcu --list | <utility> [args ...]\n");
            return 1;
        }
        if (strcmp(argv[1], "--list") == 0) {
            for (size_t i = 0U; i < kXcuCount; ++i)
                puts(kXcuTable[i].name);
            return 0;
        }
        name = argv[1];
        argOffset = 1;
    }

    XcuMainFn fn = xcu_lookup(name);
    if (fn == NULL) {
        fprintf(stderr, "xcu: %s: not found\n", name);
        return 127;
    }

    optind = 1;
    return fn(argc - argOffset, argv + argOffset);
}
