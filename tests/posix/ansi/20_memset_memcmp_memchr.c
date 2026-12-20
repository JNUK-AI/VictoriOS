#include "common.h"
int main(void) {
    unsigned char buf[16];
    memset(buf, 0x42, sizeof(buf));
    buf[9] = 0x99;
    CHECK(memchr(buf, 0x99, sizeof(buf)) == buf + 9);
    CHECK(memchr(buf, 0x01, sizeof(buf)) == NULL);
    CHECK(memcmp("abc", "abd", 2U) == 0 && memcmp("abc", "abd", 3U) < 0);
    return 0;
}
