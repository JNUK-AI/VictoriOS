#include "common.h"
#include <signal.h>
#include <time.h>
int main(void)
{
    timer_t tid         = 0;
    struct sigevent sev = { 0 };
    sev.sigev_notify    = SIGEV_NONE;
    CHECK(timer_create(CLOCK_MONOTONIC, &sev, &tid) == 0);
    struct itimerspec its = { { 0, 0 }, { 1, 0 } };
    CHECK(timer_settime(tid, 0, &its, NULL) == 0);
    struct itimerspec cur = { 0 };
    CHECK(timer_gettime(tid, &cur) == 0);
    CHECK(timer_delete(tid) == 0);
    return 0;
}
