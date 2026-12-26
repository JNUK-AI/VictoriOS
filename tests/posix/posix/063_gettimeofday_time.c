#include "common.h"
#include <sys/time.h>
#include <time.h>
int main(void) {
    struct timeval tv;
    CHECK(gettimeofday(&tv, NULL) == 0 && tv.tv_sec >= 0);
    time_t t = time(NULL);
    CHECK(t >= 0);
    return 0;
}
