#include "common.h"
int main(void)
{
    char buf[16];
    int n = snprintf(buf, sizeof(buf), "%s-%04d-%x", "os", 7, 0x2a);
    CHECK(n == 10 && strcmp(buf, "os-0007-2a") == 0);
    char small[5];
    n = snprintf(small, sizeof(small), "abcdef");
    CHECK(n == 6 && strcmp(small, "abcd") == 0);
    return 0;
}
