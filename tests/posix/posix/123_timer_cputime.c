#include "common.h"
#include <signal.h>
#include <time.h>

static volatile sig_atomic_t g_fired = 0;
static void onUsr(int s)
{
    (void)s;
    g_fired = 1;
}

int main(void)
{
    struct sigaction sa = { 0 };
    sa.sa_handler       = onUsr;
    sigemptyset(&sa.sa_mask);
    CHECK(sigaction(SIGUSR1, &sa, NULL) == 0);

    struct sigevent sev = { 0 };
    sev.sigev_notify    = SIGEV_SIGNAL;
    sev.sigev_signo     = SIGUSR1;
    timer_t tid         = 0;
    CHECK(timer_create(CLOCK_PROCESS_CPUTIME_ID, &sev, &tid) == 0);

    struct itimerspec ts = { 0 };
    ts.it_value.tv_sec   = 0;
    ts.it_value.tv_nsec  = 100000000L; /* 100 ms of process CPU time */
    CHECK(timer_settime(tid, 0, &ts, NULL) == 0);
    struct itimerspec cur = { 0 };
    CHECK(timer_gettime(tid, &cur) == 0);
    CHECK(cur.it_value.tv_nsec > 0);

    for (volatile unsigned long i = 0; i < 200000000UL && !g_fired; ++i)
        (void)i;
    CHECK(g_fired == 1);
    CHECK(timer_getoverrun(tid) >= 0);
    CHECK(timer_delete(tid) == 0);

    errno = 0;
    CHECK(timer_create(999, &sev, &tid) == -1 && errno == EINVAL);
    return 0;
}
