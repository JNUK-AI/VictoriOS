#include "common.h"
#include <wchar.h>
int main(void)
{
    wchar_t a[8];
    wmemset(a, L'X', 4U);
    a[4]         = L'\0';
    wchar_t b[8] = { 0 };
    wmemcpy(b, a, 5U);
    CHECK(wmemcmp(a, b, 5U) == 0);
    wmemmove(b + 1, b, 3U);
    CHECK(wmemchr(b, L'X', 4U) == b);
    return 0;
}
