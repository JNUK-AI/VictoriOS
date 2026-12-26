/* Sovereign multi-call POSIX.1-2024 base XCU utility declarations. */
#ifndef VICTORIOS_XCU_H
#define VICTORIOS_XCU_H

#include <limits.h>
#include <stddef.h>
#include <stdint.h>

/* Dispatch entry point for each of the 88 base POSIX.1-2024 XCU utilities. */
int xcu_awk(int argc, char** argv);
int xcu_basename(int argc, char** argv);
int xcu_bc(int argc, char** argv);
int xcu_cat(int argc, char** argv);
int xcu_chgrp(int argc, char** argv);
int xcu_chmod(int argc, char** argv);
int xcu_chown(int argc, char** argv);
int xcu_cksum(int argc, char** argv);
int xcu_cmp(int argc, char** argv);
int xcu_comm(int argc, char** argv);
int xcu_cp(int argc, char** argv);
int xcu_cut(int argc, char** argv);
int xcu_date(int argc, char** argv);
int xcu_dd(int argc, char** argv);
int xcu_df(int argc, char** argv);
int xcu_diff(int argc, char** argv);
int xcu_dirname(int argc, char** argv);
int xcu_du(int argc, char** argv);
int xcu_echo(int argc, char** argv);
int xcu_ed(int argc, char** argv);
int xcu_env(int argc, char** argv);
int xcu_expand(int argc, char** argv);
int xcu_expr(int argc, char** argv);
int xcu_false(int argc, char** argv);
int xcu_file(int argc, char** argv);
int xcu_find(int argc, char** argv);
int xcu_fold(int argc, char** argv);
int xcu_gencat(int argc, char** argv);
int xcu_getconf(int argc, char** argv);
int xcu_gettext(int argc, char** argv);
int xcu_grep(int argc, char** argv);
int xcu_head(int argc, char** argv);
int xcu_iconv(int argc, char** argv);
int xcu_id(int argc, char** argv);
int xcu_join(int argc, char** argv);
int xcu_kill(int argc, char** argv);
int xcu_link(int argc, char** argv);
int xcu_ln(int argc, char** argv);
int xcu_locale(int argc, char** argv);
int xcu_localedef(int argc, char** argv);
int xcu_logger(int argc, char** argv);
int xcu_logname(int argc, char** argv);
int xcu_lp(int argc, char** argv);
int xcu_ls(int argc, char** argv);
int xcu_m4(int argc, char** argv);
int xcu_man(int argc, char** argv);
int xcu_mkdir(int argc, char** argv);
int xcu_mkfifo(int argc, char** argv);
int xcu_more(int argc, char** argv);
int xcu_mv(int argc, char** argv);
int xcu_ngettext(int argc, char** argv);
int xcu_nohup(int argc, char** argv);
int xcu_nroff(int argc, char** argv);
int xcu_od(int argc, char** argv);
int xcu_paste(int argc, char** argv);
int xcu_patch(int argc, char** argv);
int xcu_pathchk(int argc, char** argv);
int xcu_pax(int argc, char** argv);
int xcu_pr(int argc, char** argv);
int xcu_printf(int argc, char** argv);
int xcu_ps(int argc, char** argv);
int xcu_pwd(int argc, char** argv);
int xcu_readlink(int argc, char** argv);
int xcu_realpath(int argc, char** argv);
int xcu_rm(int argc, char** argv);
int xcu_rmdir(int argc, char** argv);
int xcu_sed(int argc, char** argv);
int xcu_sh(int argc, char** argv);
int xcu_sleep(int argc, char** argv);
int xcu_sort(int argc, char** argv);
int xcu_split(int argc, char** argv);
int xcu_stty(int argc, char** argv);
int xcu_tail(int argc, char** argv);
int xcu_tee(int argc, char** argv);
int xcu_test(int argc, char** argv);
int xcu_time(int argc, char** argv);
int xcu_touch(int argc, char** argv);
int xcu_tr(int argc, char** argv);
int xcu_true(int argc, char** argv);
int xcu_tsort(int argc, char** argv);
int xcu_tty(int argc, char** argv);
int xcu_uname(int argc, char** argv);
int xcu_unexpand(int argc, char** argv);
int xcu_uniq(int argc, char** argv);
int xcu_unlink(int argc, char** argv);
int xcu_wc(int argc, char** argv);
int xcu_who(int argc, char** argv);
int xcu_xargs(int argc, char** argv);

/* Shared dispatch helper for in-process invocation from sh. */
typedef int (*XcuMainFn)(int argc, char** argv);
XcuMainFn xcu_lookup(const char* name);

/* Shared shell state and helpers across xcu_sh*.c translation units. */
#define SH_MAX_ARGS 128
#define SH_MAX_REDIRS 16
#define SH_MAX_VARS 128
#define SH_MAX_FUNCS 32
#define SH_MAX_POS 64
#define SH_BUF_SIZE 8192

typedef struct {
    char* name;
    char* value;
    int exported;
    int readonly;
} ShVar;

typedef struct {
    char* name;
    char* body;
} ShFunc;

typedef struct {
    int lastStatus;
    int optErrexit;
    int optNounset;
    int optXtrace;
    int optNoglob;
    int optPipefail;
    int interactive;
    int exitRequested;
    int exitCode;
    int returnRequested;
    int returnCode;
    int breakCount;
    int continueCount;
    char* arg0;
    char* posArgs[SH_MAX_POS];
    int posCount;
    ShVar vars[SH_MAX_VARS];
    int varCount;
    ShFunc funcs[SH_MAX_FUNCS];
    int funcCount;
    char* trapExit;
} ShState;

typedef struct {
    int fd;
    int targetFd;
    char target[PATH_MAX];
    int mode;
} ShRedir;

extern ShState g_sh;

void sh_set_var(const char* name, const char* value, int doExport);
const char* sh_get_var(const char* name);
void sh_unset_var(const char* name);
void sh_set_func(const char* name, const char* body);
const char* sh_get_func(const char* name);
int sh_hex_val(char c);
int sh_is_name_start(char c);
int sh_is_name_char(char c);
int sh_eval_script(const char* script);
void sh_append(char* dst, size_t* pos, size_t cap, const char* s);
int sh_eval_arith_str(const char* expr, long long* out);
int sh_expand_word(const char* raw, char* out, size_t outCap, int* hasUnquotedGlob);
int sh_run_builtin(int argc, char** argv, int* handled);

#endif
