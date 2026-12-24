#include "common.h"
int main(void)
{
    char buf[32];
    char* end = stpcpy(buf, "hello");
    CHECK(end == buf + 5);
    strcat(buf, " ");
    strncat(buf, "world!!", 5U);
    CHECK(strcmp(buf, "hello world") == 0);
    char nbuf[8];
    strncpy(nbuf, "ab", 8U);
    CHECK(strcmp(nbuf, "ab") == 0 && nbuf[7] == '\0');
    return 0;
}
