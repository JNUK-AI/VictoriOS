#include "common.h"
#include <errno.h>
#include <grp.h>
#include <sys/wait.h>
#include <unistd.h>

int main(void)
{
    /* Root identity at startup. */
    CHECK(getuid() == 0 && geteuid() == 0);
    CHECK(getgid() == 0 && getegid() == 0);
    CHECK(setuid(0) == 0 && setgid(0) == 0);

    /* Root drops group identity first while privileged, then drops user identity. */
    CHECK(setgid(1000) == 0);
    CHECK(getgid() == 1000 && getegid() == 1000);
    CHECK(setuid(1000) == 0);
    CHECK(getuid() == 1000 && geteuid() == 1000);

    /* A dropped process cannot regain root: EPERM, ids unchanged. */
    errno = 0;
    CHECK(setuid(0) == -1 && errno == EPERM);
    errno = 0;
    CHECK(setgid(0) == -1 && errno == EPERM);
    CHECK(getuid() == 1000 && geteuid() == 1000);
    CHECK(getgid() == 1000 && getegid() == 1000);

    /* setgroups requires privilege: EPERM after the drop. */
    gid_t g[1] = { 1000 };
    errno = 0;
    CHECK(setgroups(1, g) == -1 && errno == EPERM);
    CHECK(getgroups(0, NULL) >= 0);

    /* fork inherits the dropped credentials. */
    pid_t pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        if (getuid() != 1000 || geteuid() != 1000)
            _exit(2);
        if (getgid() != 1000 || getegid() != 1000)
            _exit(3);
        _exit(0);
    }
    int st = 0;
    CHECK(waitpid(pid, &st, 0) == pid);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0);
    return 0;
}
