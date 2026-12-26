#include "common.h"
#include <fnmatch.h>
int main(void) {
    CHECK(fnmatch("[a-c]?", "b1", 0) == 0);
    CHECK(fnmatch("[!a-c]?", "b1", 0) == FNM_NOMATCH);
    CHECK(fnmatch("[!a-c]?", "z1", 0) == 0);
    return 0;
}
