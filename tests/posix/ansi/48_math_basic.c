#include "common.h"
#include <math.h>
int main(void) {
    CHECK(fabs(-7.5) == 7.5 && fabsf(-2.25f) == 2.25f);
    CHECK(floor(3.9) == 3.0 && floor(-3.1) == -4.0);
    CHECK(ceil(3.1) == 4.0 && ceil(-3.9) == -3.0);
    CHECK(trunc(-3.9) == -3.0 && round(2.6) == 3.0);
    CHECK(fabs(fmod(7.5, 2.0) - 1.5) < 1e-9);
    return 0;
}
