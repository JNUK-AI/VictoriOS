#include "common.h"
#include <semaphore.h>
int main(void) {
    sem_t sem;
    CHECK(sem_init(&sem, 0, 1U) == 0);
    int v = -1;
    CHECK(sem_getvalue(&sem, &v) == 0 && v == 1);
    CHECK(sem_trywait(&sem) == 0 && sem_trywait(&sem) == -1 && errno == EAGAIN);
    CHECK(sem_post(&sem) == 0 && sem_wait(&sem) == 0);
    sem_destroy(&sem);
    return 0;
}
