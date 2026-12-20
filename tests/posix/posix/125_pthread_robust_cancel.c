#include "common.h"
#include <errno.h>
#include <pthread.h>
#include <unistd.h>

static pthread_mutex_t g_mtx;

static void* ownerThread(void* arg)
{
    (void)arg;
    CHECK(pthread_mutex_lock(&g_mtx) == 0);
    pthread_exit(NULL); /* die while holding the robust mutex */
    return NULL;
}

static void* cancelThread(void* arg)
{
    (void)arg;
    for (;;)
        pthread_testcancel();
    return NULL;
}

int main(void)
{
    pthread_mutexattr_t attr = { 0 };
    CHECK(pthread_mutexattr_init(&attr) == 0);
    CHECK(pthread_mutexattr_setrobust(&attr, PTHREAD_MUTEX_ROBUST) == 0);
    int robust = 0;
    CHECK(pthread_mutexattr_getrobust(&attr, &robust) == 0 && robust == PTHREAD_MUTEX_ROBUST);
    CHECK(pthread_mutex_init(&g_mtx, &attr) == 0);
    pthread_mutexattr_destroy(&attr);

    pthread_t th = 0;
    CHECK(pthread_create(&th, NULL, ownerThread, NULL) == 0);
    CHECK(pthread_join(th, NULL) == 0);

    /* The dead owner must surface EOWNERDEAD, then recover via consistent. */
    CHECK(pthread_mutex_lock(&g_mtx) == EOWNERDEAD);
    CHECK(pthread_mutex_consistent(&g_mtx) == 0);
    CHECK(pthread_mutex_unlock(&g_mtx) == 0);
    CHECK(pthread_mutex_trylock(&g_mtx) == 0);
    CHECK(pthread_mutex_unlock(&g_mtx) == 0);

    /* Deferred cancellation at pthread_testcancel. */
    pthread_t cth = 0;
    CHECK(pthread_create(&cth, NULL, cancelThread, NULL) == 0);
    usleep(50000U);
    CHECK(pthread_cancel(cth) == 0);
    void* ret = NULL;
    CHECK(pthread_join(cth, &ret) == 0);
    CHECK(ret == PTHREAD_CANCELED);
    return 0;
}
