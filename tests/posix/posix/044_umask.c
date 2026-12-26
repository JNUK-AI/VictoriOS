#include "common.h"
#include <sys/stat.h>
int main(void) {
    mode_t old = umask(0077);
    CHECK(umask(old) == 0077);
    return 0;
}
