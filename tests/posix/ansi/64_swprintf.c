#include "common.h"
#include <wchar.h>
int main(void)
{
    wchar_t buf[32] = { 0 };
    int n           = swprintf(buf, 32U, L"%s=%d", "x", 99);
    CHECK(n == 4 && wcscmp(buf, L"x=99") == 0);
    return 0;
}
