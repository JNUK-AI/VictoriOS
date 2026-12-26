#include "common.h"
int main(void) {
    char buf[64];
    CHECK(snprintf(buf, sizeof(buf), "%.2f", 3.14159) > 0);
    CHECK(strcmp(buf, "3.14") == 0);
    CHECK(snprintf(buf, sizeof(buf), "%.1f", -0.5) > 0 && strcmp(buf, "-0.5") == 0);
    return 0;
}
