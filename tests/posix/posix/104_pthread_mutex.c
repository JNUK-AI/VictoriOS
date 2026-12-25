#include "common.h"
#include <pthread.h>
static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;
static int g_cnt           = 0;
static void* inc_fn(void* arg)
{
    (void)arg;
    for (int i = 0; i < 100; ++i) {
        pthread_mutex_lock(&g_m);
        ++g_cnt;
        pthread_mutex_unlock(&g_m);
    }
    return NULL;
}
int main(void)
{
    pthread_t t1 = 0U, t2 = 0U;
    CHECK(pthread_create(&t1, NULL, inc_fn, NULL) == 0);
    CHECK(pthread_create(&t2, NULL, inc_fn, NULL) == 0);
    pthread_join(t1, NULL);
    pthread_join(t2, NULL);
    CHECK(g_cnt == 200);
    return 0;
}
