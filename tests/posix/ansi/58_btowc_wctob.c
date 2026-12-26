#include "common.h"
#include <locale.h>
#include <wchar.h>
int main(void) {
    setlocale(LC_ALL, "en_US.utf8");
    CHECK(btowc('X') == (wint_t)'X');
    CHECK(btowc(0x80) == WEOF);
    CHECK(wctob((wint_t)'Z') == 'Z');
    CHECK(wctob(0x20ACU) == EOF);
    setlocale(LC_ALL, "C");
    return 0;
}
