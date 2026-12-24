#include "common.h"
int main(void)
{
    CHECK(atoi(" -45") == -45);
    CHECK(atol("123456") == 123456L);
    CHECK(atoll("-9876543210") == -9876543210LL);
    return 0;
}
