#include "common.h"
#include <signal.h>
#include <time.h>
#include <unistd.h>
int main(void)
{
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGUSR1);
    CHECK(sigprocmask(SIG_BLOCK, &set, NULL) == 0);
    union sigval sv;
    sv.sival_int = 99;
    CHECK(sigqueue(getpid(), SIGUSR1, sv) == 0);
    siginfo_t info     = { 0 };
    struct timespec ts = { 0, 50000000L };
    CHECK(sigtimedwait(&set, &info, &ts) == SIGUSR1 && info.si_value.sival_int == 99);
    sigprocmask(SIG_UNBLOCK, &set, NULL);
    return 0;
}
