#include "common.h"
#include <errno.h>
#include <sys/wait.h>
#include <unistd.h>

int main(void)
{
    pid_t pid = getpid();

    /* The caller's pgid and sid are valid and consistent. */
    CHECK(getpgrp() > 0 && getpgid(pid) == getpgrp());
    CHECK(getsid(pid) > 0);

    /* setpgid(0, 0) is a no-op success. */
    CHECK(setpgid(0, 0) == 0);
    CHECK(getpgid(0) == getpgrp());

    /* setpgid on a nonexistent pid fails with ESRCH. */
    errno = 0;
    CHECK(setpgid(999999, 1) == -1 && errno == ESRCH);

    /* Signalling our own group and a bogus group. */
    CHECK(kill(-getpgrp(), 0) == 0);
    errno = 0;
    CHECK(kill(-999999, 0) == -1 && errno == ESRCH);

    /* A process-group leader cannot start a new session: EPERM. */
    pid_t c1 = fork();
    CHECK(c1 >= 0);
    if (c1 == 0) {
        if (setpgid(0, 0) != 0)
            _exit(2);
        errno = 0;
        if (setsid() != -1 || errno != EPERM)
            _exit(3);
        _exit(0);
    }
    int st = 0;
    CHECK(waitpid(c1, &st, 0) == c1);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0);

    /* A non-leader child detaches into a fresh session. */
    pid_t c2 = fork();
    CHECK(c2 >= 0);
    if (c2 == 0) {
        if (setsid() != getpid())
            _exit(2);
        if (getsid(0) != getpid() || getpgrp() != getpid())
            _exit(3);
        _exit(0);
    }
    CHECK(waitpid(c2, &st, 0) == c2);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0);
    return 0;
}
