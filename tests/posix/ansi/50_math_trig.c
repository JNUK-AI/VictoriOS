#include "common.h"
#include <math.h>
int main(void) {
    CHECK(fabs(sin(0.0)) < 1e-9 && fabs(cos(0.0) - 1.0) < 1e-9);
    CHECK(fabs(tan(0.0)) < 1e-9 && fabs(atan(1.0) - 0.785398163) < 1e-6);
    CHECK(fabs(atan2(1.0, 0.0) - 1.570796326) < 1e-6);
    return 0;
}
