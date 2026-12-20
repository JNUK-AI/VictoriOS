#include "common.h"
#include <wctype.h>
int main(void) {
    CHECK(iswalpha((wint_t)L'A') && iswdigit((wint_t)L'8') && iswxdigit((wint_t)L'f'));
    CHECK(iswspace((wint_t)L'\t') && iswblank((wint_t)L' ') && iswpunct((wint_t)L'!'));
    wctype_t d = wctype("alpha");
    CHECK(d != 0U && iswctype((wint_t)L'Z', d) != 0 && iswctype((wint_t)L'1', d) == 0);
    return 0;
}
