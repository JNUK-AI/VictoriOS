#include "common.h"
#include <fnmatch.h>
int main(void)
{
    CHECK(fnmatch("*.txt", "notes.txt", 0) == 0);
    CHECK(fnmatch("a/b*", "a/bcd", FNM_PATHNAME) == 0);
    CHECK(fnmatch("a*d", "a/bcd", FNM_PATHNAME) == FNM_NOMATCH);
    return 0;
}
