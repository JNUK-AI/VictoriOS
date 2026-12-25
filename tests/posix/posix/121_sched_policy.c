#include "common.h"
#include <errno.h>
#include <sched.h>
#include <sys/types.h>
int main(void)
{
    CHECK(sched_get_priority_min(SCHED_OTHER) == 0);
    CHECK(sched_get_priority_max(SCHED_OTHER) == 0);
    CHECK(sched_get_priority_min(SCHED_FIFO) >= 1);
    CHECK(sched_get_priority_max(SCHED_RR) >= sched_get_priority_min(SCHED_RR));
    CHECK(sched_get_priority_max(999) == -1 && errno == EINVAL);

    struct sched_param sp = { 0 };
    sp.sched_priority     = sched_get_priority_max(SCHED_RR);
    CHECK(sched_setscheduler(0, SCHED_RR, &sp) == 0);
    CHECK(sched_getscheduler(0) == SCHED_RR);
    struct sched_param got = { 0 };
    CHECK(sched_getparam(0, &got) == 0 && got.sched_priority == sp.sched_priority);

    struct sched_param bad  = { 0 };
    bad.sched_priority      = 1000;
    struct sched_param zero = { 0 };
    errno                   = 0;
    CHECK(sched_setscheduler(0, SCHED_FIFO, &bad) == -1 && errno == EINVAL);
    errno = 0;
    CHECK(sched_setscheduler(0, 999, &bad) == -1 && errno == EINVAL);
    errno = 0;
    CHECK(sched_setscheduler(999999, SCHED_OTHER, &zero) == -1 && errno == ESRCH);

    CHECK(sched_setscheduler(0, SCHED_OTHER, &zero) == 0);
    CHECK(sched_getscheduler(0) == SCHED_OTHER);
    CHECK(sched_yield() == 0);
    return 0;
}
