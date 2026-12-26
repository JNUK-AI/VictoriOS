#include "common.h"
#include <wchar.h>
int main(void) {
    wchar_t buf[16];
    wcscpy(buf, L"banana");
    CHECK(wcschr(buf, L'n') == buf + 2);
    CHECK(wcsrchr(buf, L'n') == buf + 4);
    wchar_t dst[8];
    wcsncpy(dst, L"hi", 6U);
    CHECK(dst[0] == L'h' && dst[5] == L'\0');
    return 0;
}
