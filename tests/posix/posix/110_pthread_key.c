#include "common.h"
#include <pthread.h>
static pthread_key_t g_k = 0U;
static int g_dtor        = 0;
static void dtor_cb(void* v)
{
    if (v != NULL)
        __atomic_fetch_add(&g_dtor, 1, __ATOMIC_RELAXED);
}
static void* key_fn(void* arg)
{
    pthread_setspecific(g_k, arg);
    CHECK(pthread_getspecific(g_k) == arg);
    return NULL;
}
int main(void)
{
    CHECK(pthread_key_create(&g_k, dtor_cb) == 0);
    pthread_t th = 0U;
    CHECK(pthread_create(&th, NULL, key_fn, (void*)(intptr_t)7) == 0);
    pthread_join(th, NULL);
    CHECK(g_dtor == 1);
    pthread_key_delete(g_k);
    return 0;
}
