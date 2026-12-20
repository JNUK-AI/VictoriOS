#include "common.h"
int main(void) {
    static char kv[] = "P_PUT=123";
    CHECK(putenv(kv) == 0 && strcmp(getenv("P_PUT"), "123") == 0);
    CHECK(clearenv() == 0 && getenv("P_PUT") == NULL);
    return 0;
}
