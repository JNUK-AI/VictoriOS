#include "common.h"
#include <unistd.h>
int main(void) {
    CHECK(sysconf(_SC_PAGESIZE) == 4096L);
    CHECK(sysconf(_SC_CLK_TCK) > 0L);
    CHECK(sysconf(_SC_OPEN_MAX) > 0L);
    return 0;
}
