#include "common.h"
int main(void) {
    CHECK(abs(-42) == 42 && abs(42) == 42);
    CHECK(labs(-100000L) == 100000L);
    CHECK(llabs(-9000000000LL) == 9000000000LL);
    div_t d = div(17, 5);
    CHECK(d.quot == 3 && d.rem == 2);
    ldiv_t ld = ldiv(-17L, 5L);
    CHECK(ld.quot == -3L && ld.rem == -2L);
    lldiv_t lld = lldiv(10000000003LL, 10LL);
    CHECK(lld.quot == 1000000000LL && lld.rem == 3LL);
    return 0;
}
