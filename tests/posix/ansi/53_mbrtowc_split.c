#include "common.h"
#include <locale.h>
#include <wchar.h>
int main(void)
{
    setlocale(LC_ALL, "en_US.utf8");
    mbstate_t st = { 0 };
    wchar_t wc   = 0;
    CHECK(mbrtowc(&wc, "\xF0\x9F", 2U, &st) == (size_t)-2);
    CHECK(mbrtowc(&wc, "\x98\x80", 2U, &st) == 2U && wc == 0x1F600);
    CHECK(mbsinit(&st) != 0);
    setlocale(LC_ALL, "C");
    return 0;
}
