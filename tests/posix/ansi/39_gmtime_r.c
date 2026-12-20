#include "common.h"
#include <time.h>
int main(void) {
    time_t t = 0;
    struct tm tm0;
    CHECK(gmtime_r(&t, &tm0) == &tm0);
    CHECK(tm0.tm_year == 70 && tm0.tm_mon == 0 && tm0.tm_mday == 1);
    CHECK(gmtime(&t)->tm_hour == 0);
    return 0;
}
