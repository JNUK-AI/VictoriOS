#include "common.h"
#include <fcntl.h>
#include <unistd.h>
int main(void)
{
    int fds[2];
    CHECK(pipe2(fds, O_CLOEXEC | O_NONBLOCK) == 0);
    CHECK((fcntl(fds[0], F_GETFD) & FD_CLOEXEC) != 0);
    CHECK(write(fds[1], "ping", 4U) == 4);
    char buf[8] = { 0 };
    CHECK(read(fds[0], buf, 4U) == 4 && strcmp(buf, "ping") == 0);
    close(fds[0]);
    close(fds[1]);
    return 0;
}
