#include "common.h"
#include <time.h>
#include <wchar.h>
int main(void)
{
    time_t t = 0;
    struct tm tm0;
    gmtime_r(&t, &tm0);
    wchar_t buf[32] = { 0 };
    CHECK(wcsftime(buf, 32U, L"%Y-%m-%d", &tm0) == 10U);
    CHECK(wcscmp(buf, L"1970-01-01") == 0);
    return 0;
}
