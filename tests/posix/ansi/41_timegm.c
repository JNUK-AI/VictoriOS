#include "common.h"
#include <time.h>
int main(void)
{
    struct tm t  = { 0 };
    t.tm_year    = 70;
    t.tm_mon     = 0;
    t.tm_mday    = 2;
    time_t epoch = mktime(&t);
    CHECK(epoch == 86400);
    struct tm back;
    CHECK(gmtime_r(&epoch, &back) == &back && back.tm_mday == 2);
    return 0;
}
