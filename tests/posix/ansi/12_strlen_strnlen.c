#include "common.h"
int main(void)
{
    CHECK(strlen("") == 0U);
    CHECK(strlen("victorios") == 9U);
    CHECK(strnlen("victorios", 4U) == 4U);
    CHECK(strnlen("victorios", 20U) == 9U);
    return 0;
}
