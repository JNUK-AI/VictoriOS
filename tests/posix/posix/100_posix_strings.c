#include "common.h"
#include <strings.h>
int main(void)
{
    const char s[] = "hello-world";
    CHECK(memrchr(s, 'o', 11U) == s + 7);
    char buf[16];
    char* end = (char*)mempcpy(buf, "abc", 3U);
    *end      = '\0';
    CHECK(strcmp(buf, "abc") == 0 && ffs(8) == 4 && ffs(0) == 0);
    bzero(buf, sizeof(buf));
    CHECK(buf[0] == 0 && buf[15] == 0);
    char* dup = strdup("dup");
    CHECK(dup != NULL && strcmp(dup, "dup") == 0);
    free(dup);
    return 0;
}
