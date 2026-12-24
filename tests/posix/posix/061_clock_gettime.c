#include "common.h"
#include <time.h>
int main(void)
{
    struct timespec r1, r2, res;
    CHECK(clock_getres(CLOCK_MONOTONIC, &res) == 0 && res.tv_nsec > 0);
    CHECK(clock_gettime(CLOCK_MONOTONIC, &r1) == 0);
    CHECK(clock_gettime(CLOCK_REALTIME, &r2) == 0 && r2.tv_sec >= 0);
    return 0;
}
