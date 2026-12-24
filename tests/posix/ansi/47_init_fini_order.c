#include "common.h"
static int g_ctor = 0;
__attribute__((constructor)) static void init_fn(void)
{
    g_ctor = 42;
}
int main(void)
{
    CHECK(g_ctor == 42);
    return 0;
}
