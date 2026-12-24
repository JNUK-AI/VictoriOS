#include "common.h"
int main(void)
{
    CHECK(strspn("12345abc", "0123456789") == 5U);
    CHECK(strcspn("abc123", "0123456789") == 3U);
    const char* p = strpbrk("hello:world", ":;");
    CHECK(p != NULL && *p == ':');
    return 0;
}
