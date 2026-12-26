#include "common.h"
#include <math.h>
int main(void) {
    CHECK(fabs(sqrt(81.0) - 9.0) < 1e-9);
    CHECK(fabs(exp(0.0) - 1.0) < 1e-9);
    CHECK(fabs(log(exp(2.0)) - 2.0) < 1e-6);
    CHECK(fabs(log10(1000.0) - 3.0) < 1e-9);
    CHECK(fabs(pow(3.0, 4.0) - 81.0) < 1e-9);
    return 0;
}
