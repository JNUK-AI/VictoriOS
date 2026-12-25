#include "common.h"
#include <locale.h>
#include <wchar.h>
int main(void)
{
    CHECK(setlocale(LC_ALL, "C.utf8") != NULL && MB_CUR_MAX == 4U);
    mbstate_t st = { 0 };
    wchar_t wc   = 0;
    CHECK(mbrtowc(&wc, "\xE2\x82\xAC", 3U, &st) == 3U && wc == 0x20AC);
    char buf[8] = { 0 };
    CHECK(wcrtomb(buf, 0x20AC, &st) == 3U && memcmp(buf, "\xE2\x82\xAC", 3U) == 0);
    setlocale(LC_ALL, "C");
    return 0;
}
