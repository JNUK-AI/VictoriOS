#include "common.h"
int main(void)
{
    CHECK(setenv("VICTORIOS_VAR", "v1", 1) == 0);
    CHECK(strcmp(getenv("VICTORIOS_VAR"), "v1") == 0);
    CHECK(setenv("VICTORIOS_VAR", "v2", 0) == 0 && strcmp(getenv("VICTORIOS_VAR"), "v1") == 0);
    CHECK(setenv("VICTORIOS_VAR", "v2", 1) == 0 && strcmp(getenv("VICTORIOS_VAR"), "v2") == 0);
    CHECK(unsetenv("VICTORIOS_VAR") == 0 && getenv("VICTORIOS_VAR") == NULL);
    return 0;
}
