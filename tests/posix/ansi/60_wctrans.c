#include "common.h"
#include <wctype.h>
int main(void)
{
    CHECK(towlower((wint_t)L'G') == (wint_t)L'g');
    CHECK(towupper((wint_t)0xE9) == (wint_t)0xC9);
    wctrans_t tr = wctrans("toupper");
    CHECK(tr != 0U && towctrans((wint_t)L'a', tr) == (wint_t)L'A');
    return 0;
}
