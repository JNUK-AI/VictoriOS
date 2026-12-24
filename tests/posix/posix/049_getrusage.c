#include "common.h"
#include <sys/resource.h>
int main(void)
{
    struct rusage ru;
    CHECK(getrusage(RUSAGE_SELF, &ru) == 0 && ru.ru_utime.tv_sec >= 0);
    return 0;
}
