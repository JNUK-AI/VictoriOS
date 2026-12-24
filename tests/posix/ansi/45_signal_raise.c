#include "common.h"
#include <signal.h>
static volatile sig_atomic_t g_seen = 0;
static void handler(int sig)
{
    g_seen = sig;
}
int main(void)
{
    CHECK(signal(SIGUSR1, handler) != SIG_ERR);
    CHECK(raise(SIGUSR1) == 0);
    CHECK(g_seen == SIGUSR1);
    return 0;
}
