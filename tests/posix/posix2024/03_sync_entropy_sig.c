#define _POSIX_C_SOURCE 202405L
#include <dlfcn.h>
#include <errno.h>
#include <libintl.h>
#include <poll.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

int main(void)
{
    unsigned char entropy[32];
    for (size_t i = 0U; i < sizeof(entropy); ++i)
        entropy[i] = 0U;
    if (getentropy(entropy, sizeof(entropy)) != 0)
        return 1;
    int nonzero = 0;
    for (size_t i = 0U; i < sizeof(entropy); ++i) {
        if (entropy[i] != 0U)
            nonzero = 1;
    }
    if (!nonzero)
        return 2;

    unsigned char big[257];
    errno = 0;
    if (getentropy(big, sizeof(big)) != -1 || errno != EIO)
        return 3;

    struct timespec dl;
    clock_gettime(CLOCK_MONOTONIC, &dl);
    dl.tv_sec += 1;

    pthread_mutex_t mtx;
    pthread_mutex_init(&mtx, NULL);
    if (pthread_mutex_clocklock(&mtx, 99, &dl) != EINVAL)
        return 4;
    if (pthread_mutex_clocklock(&mtx, CLOCK_MONOTONIC, &dl) != 0)
        return 5;
    pthread_mutex_unlock(&mtx);
    pthread_mutex_destroy(&mtx);

    pthread_rwlock_t rw;
    pthread_rwlock_init(&rw, NULL);
    if (pthread_rwlock_clockrdlock(&rw, 99, &dl) != EINVAL)
        return 6;
    if (pthread_rwlock_clockrdlock(&rw, CLOCK_MONOTONIC, &dl) != 0)
        return 7;
    pthread_rwlock_unlock(&rw);
    if (pthread_rwlock_clockwrlock(&rw, CLOCK_MONOTONIC, &dl) != 0)
        return 8;
    pthread_rwlock_unlock(&rw);
    pthread_rwlock_destroy(&rw);

    sem_t sem;
    sem_init(&sem, 0, 1);
    errno = 0;
    if (sem_clockwait(&sem, 99, &dl) != -1 || errno != EINVAL)
        return 9;
    if (sem_clockwait(&sem, CLOCK_MONOTONIC, &dl) != 0)
        return 10;
    sem_destroy(&sem);

    char name[SIG2STR_MAX];
    int signum = 0;
    if (sig2str(SIGINT, name) != 0 || strcmp(name, "INT") != 0)
        return 11;
    if (str2sig("TERM", &signum) != 0 || signum != SIGTERM)
        return 12;

    struct timespec zero = { 0, 0 };
    if (ppoll(NULL, 0, &zero, NULL) != 0)
        return 13;

    Dl_info dli;
    if (dladdr((const void*)main, &dli) != 0)
        return 14;

    if (strcmp(gettext("hello"), "hello") != 0)
        return 15;
    if (strcmp(ngettext("item", "items", 2UL), "items") != 0)
        return 16;
    if (strcmp(dngettext("dom", "item", "items", 1UL), "item") != 0)
        return 17;
    if (strcmp(dcngettext("dom", "item", "items", 2UL, LC_MESSAGES), "items") != 0)
        return 18;
    if (strcmp(gettext_l("hello", LC_GLOBAL_LOCALE), "hello") != 0)
        return 19;
    if (strcmp(dgettext_l("dom", "hello", LC_GLOBAL_LOCALE), "hello") != 0)
        return 20;
    if (strcmp(dcgettext_l("dom", "hello", LC_MESSAGES, LC_GLOBAL_LOCALE), "hello") != 0)
        return 21;
    if (strcmp(ngettext_l("item", "items", 1UL, LC_GLOBAL_LOCALE), "item") != 0)
        return 22;
    if (strcmp(dngettext_l("dom", "item", "items", 0UL, LC_GLOBAL_LOCALE), "items") != 0)
        return 23;
    if (strcmp(dcngettext_l("dom", "item", "items", 1UL, LC_MESSAGES, LC_GLOBAL_LOCALE), "item") != 0)
        return 24;
    return 0;
}
