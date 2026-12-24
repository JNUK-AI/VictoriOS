#include "common.h"
#include <poll.h>
#include <unistd.h>
int main(void)
{
    int fds[2];
    CHECK(pipe(fds) == 0);
    struct pollfd pfd = { fds[0], POLLIN, 0 };
    CHECK(poll(&pfd, 1U, 0) == 0);
    CHECK(write(fds[1], "a", 1U) == 1);
    CHECK(poll(&pfd, 1U, 100) == 1 && (pfd.revents & POLLIN) != 0);
    close(fds[0]);
    close(fds[1]);
    return 0;
}
