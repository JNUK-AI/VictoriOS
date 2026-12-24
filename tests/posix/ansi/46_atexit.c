#include "common.h"
static int g_ran = 0;
static void on_exit_cb(void)
{
    g_ran = 1;
    (void)g_ran;
}
int main(void)
{
    CHECK(atexit(on_exit_cb) == 0);
    return 0;
}
