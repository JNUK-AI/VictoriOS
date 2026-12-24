#include "common.h"
#include <pthread.h>
static pthread_barrier_t g_bar;
static int g_ser = 0;
static void* bar_fn(void* arg)
{
    (void)arg;
    if (pthread_barrier_wait(&g_bar) == PTHREAD_BARRIER_SERIAL_THREAD)
        __atomic_fetch_add(&g_ser, 1, __ATOMIC_RELAXED);
    return NULL;
}
int main(void)
{
    CHECK(pthread_barrier_init(&g_bar, NULL, 2U) == 0);
    pthread_t t1 = 0U, t2 = 0U;
    CHECK(pthread_create(&t1, NULL, bar_fn, NULL) == 0);
    CHECK(pthread_create(&t2, NULL, bar_fn, NULL) == 0);
    pthread_join(t1, NULL);
    pthread_join(t2, NULL);
    CHECK(g_ser == 1);
    pthread_barrier_destroy(&g_bar);
    return 0;
}
