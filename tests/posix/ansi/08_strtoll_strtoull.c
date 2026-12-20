#include "common.h"
int main(void) {
    char* end = NULL;
    CHECK(strtoll("9223372036854775807", &end, 10) == 9223372036854775807LL);
    CHECK(strtoull("0xffffffffffffffff", &end, 16) == 0xFFFFFFFFFFFFFFFFULL);
    return 0;
}
