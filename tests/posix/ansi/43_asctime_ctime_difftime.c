#include "common.h"
#include <time.h>
int main(void) {
    time_t t0 = 0;
    time_t t1 = 100;
    CHECK(difftime(t1, t0) == 100.0);
    struct tm tm0;
    gmtime_r(&t0, &tm0);
    char abuf[64], cbuf[64];
    CHECK(asctime_r(&tm0, abuf) == abuf && strstr(abuf, "1970") != NULL);
    CHECK(ctime_r(&t0, cbuf) == cbuf && strstr(cbuf, "1970") != NULL);
    return 0;
}
