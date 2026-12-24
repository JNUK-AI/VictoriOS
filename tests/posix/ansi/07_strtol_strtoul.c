#include "common.h"
int main(void)
{
    char* end = NULL;
    CHECK(strtol("  -123xyz", &end, 10) == -123L && strcmp(end, "xyz") == 0);
    CHECK(strtol("0x1f", &end, 0) == 31L && *end == '\0');
    CHECK(strtoul("077", &end, 0) == 63UL && *end == '\0');
    return 0;
}
