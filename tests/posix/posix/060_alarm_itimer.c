#include "common.h"
#include <signal.h>
#include <sys/time.h>
#include <unistd.h>
static volatile sig_atomic_t g_alrm = 0;
static void on_a(int s)
{
    (void)s;
    g_alrm = 1;
}
int main(void)
{
    signal(SIGALRM, on_a);
    struct itimerval it = { { 0, 0 }, { 0, 20000 } };
    CHECK(setitimer(ITIMER_REAL, &it, NULL) == 0);
    struct itimerval cur;
    CHECK(getitimer(ITIMER_REAL, &cur) == 0);
    for (int i = 0; i < 50 && !g_alrm; ++i)
        usleep(10000);
    CHECK(g_alrm == 1);
    CHECK(alarm(0U) == 0U);
    return 0;
}
