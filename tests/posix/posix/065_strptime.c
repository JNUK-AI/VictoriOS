#include "common.h"
#include <time.h>
int main(void)
{
    struct tm t = { 0 };
    char* end   = strptime("2026-12-14 08:30:05", "%Y-%m-%d %H:%M:%S", &t);
    CHECK(end != NULL && *end == '\0');
    CHECK(t.tm_year == 126 && t.tm_mon == 11 && t.tm_mday == 14 && t.tm_hour == 8 && t.tm_min == 30 && t.tm_sec == 5);
    return 0;
}
