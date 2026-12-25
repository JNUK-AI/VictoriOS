#include "common.h"
#include <pthread.h>
static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static int g_calls           = 0;
static void init_cb(void)
{
    ++g_calls;
}
int main(void)
{
    CHECK(pthread_once(&g_once, init_cb) == 0);
    CHECK(pthread_once(&g_once, init_cb) == 0);
    CHECK(g_calls == 1);
    return 0;
}
