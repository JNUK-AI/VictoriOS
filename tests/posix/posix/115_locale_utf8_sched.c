#include "common.h"
#include <langinfo.h>
#include <locale.h>
#include <sched.h>
#include <wchar.h>
int main(void) {
    locale_t loc = newlocale(LC_CTYPE_MASK, "en_US.utf8", NULL);
    CHECK(loc != NULL);
    locale_t prev = uselocale(loc);
    CHECK(strcmp(nl_langinfo(CODESET), "UTF-8") == 0);
    uselocale(prev);
    freelocale(loc);
    CHECK(wcwidth(0x4E2D) == 2 && wcwidth(L'A') == 1);
    wchar_t* wd = wcsdup(L"wide");
    CHECK(wd != NULL && wcscmp(wd, L"wide") == 0);
    free(wd);
    cpu_set_t mask;
    CPU_ZERO(&mask);
    CHECK(sched_getaffinity(0, sizeof(mask), &mask) == 0 && CPU_ISSET(0U, &mask));
    CHECK(sched_yield() == 0);
    return 0;
}
