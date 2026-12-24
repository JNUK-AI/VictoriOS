#include "common.h"
#include <pthread.h>
static void* worker(void* arg)
{
    return (void*)((intptr_t)arg * 3);
}
int main(void)
{
    pthread_t th = 0U;
    CHECK(pthread_create(&th, NULL, worker, (void*)(intptr_t)14) == 0);
    CHECK(pthread_equal(th, pthread_self()) == 0);
    void* ret = NULL;
    CHECK(pthread_join(th, &ret) == 0 && (intptr_t)ret == 42);
    return 0;
}
