#include "common.h"
#include <time.h>
int main(void)
{
    struct tm t  = { 0 };
    t.tm_year    = 124;
    t.tm_mon     = 5;
    t.tm_mday    = 15;
    t.tm_hour    = 12;
    time_t epoch = mktime(&t);
    CHECK(epoch > 0);
    struct tm back;
    CHECK(localtime_r(&epoch, &back) == &back && back.tm_year == 124 && back.tm_mon == 5);
    return 0;
}
