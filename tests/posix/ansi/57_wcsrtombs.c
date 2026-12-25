#include "common.h"
#include <locale.h>
#include <wchar.h>
int main(void)
{
    setlocale(LC_ALL, "en_US.utf8");
    const wchar_t* w = L"A\u00E9";
    char buf[16]     = { 0 };
    mbstate_t st     = { 0 };
    CHECK(wcsrtombs(buf, &w, sizeof(buf), &st) == 3U && w == NULL);
    CHECK(memcmp(buf, "A\xC3\xA9", 4U) == 0);
    char b2[8] = { 0 };
    CHECK(wcstombs(b2, L"ok", sizeof(b2)) == 2U && strcmp(b2, "ok") == 0);
    setlocale(LC_ALL, "C");
    return 0;
}
