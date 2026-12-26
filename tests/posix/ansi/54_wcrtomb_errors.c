#include "common.h"
#include <locale.h>
#include <wchar.h>
int main(void) {
    setlocale(LC_ALL, "en_US.utf8");
    mbstate_t st = { 0 };
    char buf[8];
    CHECK(wcrtomb(buf, (wchar_t)0xD800, &st) == (size_t)-1 && errno == EILSEQ);
    setlocale(LC_ALL, "C");
    return 0;
}
