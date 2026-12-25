#include "common.h"
#include <locale.h>
#include <wchar.h>
int main(void)
{
    setlocale(LC_ALL, "en_US.utf8");
    const char* s = "A\xC3\xA9";
    wchar_t w[4]  = { 0 };
    mbstate_t st  = { 0 };
    CHECK(mbsrtowcs(w, &s, 4U, &st) == 2U && s == NULL && w[0] == L'A' && w[1] == 0xE9);
    wchar_t w2[4] = { 0 };
    CHECK(mbstowcs(w2, "hi", 4U) == 2U && w2[1] == L'i');
    setlocale(LC_ALL, "C");
    return 0;
}
