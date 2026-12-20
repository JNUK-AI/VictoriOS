#include "common.h"
#include <sys/resource.h>
int main(void) {
    struct rlimit rl;
    CHECK(getrlimit(RLIMIT_NOFILE, &rl) == 0 && rl.rlim_cur > 0ULL);
    CHECK(setrlimit(RLIMIT_NOFILE, &rl) == 0);
    return 0;
}
