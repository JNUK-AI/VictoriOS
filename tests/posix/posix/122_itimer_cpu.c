#include "common.h"
#include <signal.h>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>

static volatile sig_atomic_t g_vtalrm = 0;
static volatile sig_atomic_t g_prof   = 0;

static void onVt(int s)
{
    (void)s;
    g_vtalrm = 1;
}
static void onProf(int s)
{
    (void)s;
    g_prof = 1;
}

int main(void)
{
    struct sigaction sa = { 0 };
    sa.sa_handler       = onVt;
    sigemptyset(&sa.sa_mask);
    CHECK(sigaction(SIGVTALRM, &sa, NULL) == 0);
    sa.sa_handler = onProf;
    CHECK(sigaction(SIGPROF, &sa, NULL) == 0);

    struct itimerval it = { 0 };
    it.it_value.tv_sec  = 0;
    it.it_value.tv_usec = 100000; /* 100 ms of user CPU time */
    CHECK(setitimer(ITIMER_VIRTUAL, &it, NULL) == 0);
    struct itimerval cur = { 0 };
    CHECK(getitimer(ITIMER_VIRTUAL, &cur) == 0);
    CHECK(cur.it_value.tv_usec > 0 && cur.it_value.tv_usec <= 100000);

    struct itimerval pit = { 0 };
    pit.it_value.tv_sec  = 0;
    pit.it_value.tv_usec = 100000;
    CHECK(setitimer(ITIMER_PROF, &pit, NULL) == 0);

    for (volatile unsigned long i = 0; i < 200000000UL && !g_vtalrm; ++i)
        (void)i;
    CHECK(g_vtalrm == 1);
    for (volatile unsigned long i = 0; i < 200000000UL && !g_prof; ++i)
        (void)i;
    CHECK(g_prof == 1);

    struct itimerval off = { 0 };
    CHECK(setitimer(ITIMER_VIRTUAL, &off, NULL) == 0);
    errno = 0;
    CHECK(setitimer(999, &it, NULL) == -1 && errno == EINVAL);
    return 0;
}
