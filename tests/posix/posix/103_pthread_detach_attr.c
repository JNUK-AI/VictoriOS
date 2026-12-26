#include "common.h"
#include <pthread.h>
#include <unistd.h>
static int g_done = 0;
static void* detached_fn(void* arg) {
    (void)arg;
    __atomic_store_n(&g_done, 1, __ATOMIC_RELEASE);
    return NULL;
}
int main(void) {
    pthread_attr_t attr;
    CHECK(pthread_attr_init(&attr) == 0);
    CHECK(pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED) == 0);
    pthread_t th = 0U;
    CHECK(pthread_create(&th, &attr, detached_fn, NULL) == 0);
    pthread_attr_destroy(&attr);
    for (int i = 0; i < 100 && __atomic_load_n(&g_done, __ATOMIC_ACQUIRE) == 0; ++i)
        usleep(5000);
    CHECK(__atomic_load_n(&g_done, __ATOMIC_ACQUIRE) == 1);
    return 0;
}
