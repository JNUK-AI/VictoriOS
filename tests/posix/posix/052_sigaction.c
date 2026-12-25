#include "common.h"
#include <signal.h>
#include <unistd.h>
static volatile sig_atomic_t g_got = 0;
static void on_sig(int sig)
{
    g_got = sig;
}
int main(void)
{
    struct sigaction sa = { 0 };
    sa.sa_handler       = on_sig;
    sigemptyset(&sa.sa_mask);
    CHECK(sigaction(SIGUSR2, &sa, NULL) == 0);
    CHECK(kill(getpid(), SIGUSR2) == 0 && g_got == SIGUSR2);
    return 0;
}
