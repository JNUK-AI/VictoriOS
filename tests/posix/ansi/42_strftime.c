#include "common.h"
#include <time.h>
int main(void)
{
    time_t t = 86400;
    struct tm tmVal;
    gmtime_r(&t, &tmVal);
    char buf[32];
    CHECK(strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tmVal) == 19U);
    CHECK(strcmp(buf, "1970-01-02 00:00:00") == 0);
    return 0;
}
