#include "common.h"
#include <pthread.h>
int main(void) {
    pthread_spinlock_t sp;
    CHECK(pthread_spin_init(&sp, PTHREAD_PROCESS_PRIVATE) == 0);
    CHECK(pthread_spin_lock(&sp) == 0 && pthread_spin_trylock(&sp) == EBUSY && pthread_spin_unlock(&sp) == 0);
    pthread_spin_destroy(&sp);
    sigset_t old;
    CHECK(pthread_sigmask(SIG_SETMASK, NULL, &old) == 0);
    return 0;
}
