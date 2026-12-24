#include "common.h"
#include <signal.h>
#include <unistd.h>
static volatile sig_atomic_t g_fired = 0;
static void on_alrm(int s)
{
    (void)s;
    g_fired = 1;
}
int main(void)
{
    signal(SIGALRM, on_alrm);
    sigset_t blk, empty;
    sigemptyset(&blk);
    sigaddset(&blk, SIGALRM);
    sigemptyset(&empty);
    sigprocmask(SIG_BLOCK, &blk, NULL);
    kill(getpid(), SIGALRM);
    CHECK(sigsuspend(&empty) == -1 && errno == EINTR && g_fired == 1);
    sigprocmask(SIG_UNBLOCK, &blk, NULL);
    return 0;
}
