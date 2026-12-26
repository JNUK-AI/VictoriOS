#include "common.h"
int main(void) {
    char buf[16] = "1234567890";
    memmove(buf + 2, buf, 6U);
    CHECK(memcmp(buf, "1212345690", 10U) == 0);
    char dst[8];
    memcpy(dst, "posix", 6U);
    CHECK(strcmp(dst, "posix") == 0);
    return 0;
}
