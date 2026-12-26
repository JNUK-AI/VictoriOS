#include "common.h"
#include <locale.h>
int main(void) {
    CHECK(strcmp(setlocale(LC_ALL, NULL), "C") == 0);
    CHECK(MB_CUR_MAX == 1U);
    struct lconv* lc = localeconv();
    CHECK(lc != NULL && strcmp(lc->decimal_point, ".") == 0);
    return 0;
}
