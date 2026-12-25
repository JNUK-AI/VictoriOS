#include "common.h"
#include <pthread.h>
static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_c  = PTHREAD_COND_INITIALIZER;
static int g_flag          = 0;
static void* sig_fn(void* arg)
{
    (void)arg;
    pthread_mutex_lock(&g_m);
    g_flag = 1;
    pthread_cond_broadcast(&g_c);
    pthread_mutex_unlock(&g_m);
    return NULL;
}
int main(void)
{
    pthread_t th = 0U;
    CHECK(pthread_create(&th, NULL, sig_fn, NULL) == 0);
    pthread_mutex_lock(&g_m);
    while (g_flag == 0)
        pthread_cond_wait(&g_c, &g_m);
    pthread_mutex_unlock(&g_m);
    pthread_join(th, NULL);
    return 0;
}
