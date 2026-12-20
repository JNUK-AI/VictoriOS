#include "common.h"
#include <locale.h>
#include <wchar.h>
int main(void) {
    setlocale(LC_ALL, "en_US.utf8");
    mbstate_t st = { 0 };
    CHECK(mbrlen("\xC3\xA9", 2U, &st) == 2U);
    CHECK(mblen("\xC3\xA9", 2U) == 2);
    CHECK(mblen("", 1U) == 0);
    setlocale(LC_ALL, "C");
    return 0;
}
