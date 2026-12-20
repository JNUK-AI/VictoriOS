#include "common.h"
#include <wchar.h>
int main(void) {
    CHECK(wcslen(L"posix") == 5U && wcsnlen(L"posix", 3U) == 3U);
    CHECK(wcscmp(L"abc", L"abc") == 0 && wcsncmp(L"abcd", L"abcz", 3U) == 0);
    return 0;
}
