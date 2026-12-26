#include "common.h"
#include <setjmp.h>
#include <signal.h>
static jmp_buf g_jb;
int main(void) {
    sigset_t set, cur;
    sigemptyset(&set);
    sigaddset(&set, SIGUSR1);
    CHECK(sigprocmask(SIG_BLOCK, &set, NULL) == 0);
    int rc = setjmp(g_jb);
    if (rc == 0)
        longjmp(g_jb, 55);
    CHECK(rc == 55);
    CHECK(sigprocmask(SIG_SETMASK, NULL, &cur) == 0 && sigismember(&cur, SIGUSR1) == 1);
    sigprocmask(SIG_UNBLOCK, &set, NULL);
    return 0;
}
