#include "common.h"
#include <signal.h>
#include <time.h>
#include <unistd.h>
int main(void) {
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGUSR1);
    CHECK(sigprocmask(SIG_BLOCK, &set, NULL) == 0);
    CHECK(kill(getpid(), SIGUSR1) == 0);
    siginfo_t info;
    struct timespec ts = { 0, 50000000L };
    CHECK(sigtimedwait(&set, &info, &ts) == SIGUSR1 && info.si_signo == SIGUSR1);
    sigprocmask(SIG_UNBLOCK, &set, NULL);
    return 0;
}
