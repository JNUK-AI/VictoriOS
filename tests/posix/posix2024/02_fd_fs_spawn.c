#define _POSIX_C_SOURCE 202405L
#include <devctl.h>
#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <unistd.h>

int main(void)
{
    if (FD_CLOFORK == 0 || O_CLOFORK == 0 || F_DUPFD_CLOFORK == 0)
        return 1;
    if (SOCK_CLOFORK == 0 || MSG_CMSG_CLOFORK == 0U)
        return 2;

    int pfd[2] = { -1, -1 };
    if (pipe2(pfd, O_CLOEXEC) != 0)
        return 3;

    errno = 0;
    if (dup3(pfd[0], pfd[0], O_CLOEXEC) != -1 || errno != EINVAL)
        return 4;

    int duped = dup3(pfd[0], 20, O_CLOEXEC);
    if (duped != 20)
        return 5;
    if (posix_close(duped, POSIX_CLOSE_RESTART) != 0)
        return 6;
    if (posix_close(pfd[0], 0) != 0 || posix_close(pfd[1], 0) != 0)
        return 7;

    char tmpl[] = "/tmp/p24_XXXXXX";
    int tfd     = mkostemp(tmpl, O_CLOEXEC);
    if (tfd < 0)
        return 8;
    (void)posix_close(tfd, 0);
    (void)unlink(tmpl);

    posix_spawn_file_actions_t fa;
    if (posix_spawn_file_actions_init(&fa) != 0)
        return 9;
    if (posix_spawn_file_actions_addchdir(&fa, "/tmp") != 0)
        return 10;
    if (posix_spawn_file_actions_addfchdir(&fa, 0) != 0)
        return 11;
    if (posix_spawn_file_actions_destroy(&fa) != 0)
        return 12;

    int info = -1;
    if (posix_devctl(-1, 0, NULL, 0U, &info) != EBADF)
        return 13;
    return 0;
}
