#include "common.h"
#include <sys/sysinfo.h>
int main(void) {
    struct sysinfo si;
    CHECK(sysinfo(&si) == 0 && si.totalram > 0UL && si.mem_unit > 0U);
    return 0;
}
