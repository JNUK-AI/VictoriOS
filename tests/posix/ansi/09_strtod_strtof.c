#include "common.h"
#include <math.h>
int main(void)
{
    char* end = NULL;
    double d  = strtod(" -3.25e2!", &end);
    CHECK(fabs(d + 325.0) < 1e-6 && *end == '!');
    float f = strtof("1.5", &end);
    CHECK(fabs((double)f - 1.5) < 1e-5 && *end == '\0');
    CHECK(fabs(atof("42.5") - 42.5) < 1e-6);
    return 0;
}
