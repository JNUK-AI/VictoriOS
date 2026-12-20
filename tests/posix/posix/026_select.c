#include "common.h"
#include <sys/select.h>
#include <unistd.h>
int main(void) {
    int fds[2];
    CHECK(pipe(fds) == 0);
    CHECK(write(fds[1], "s", 1U) == 1);
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(fds[0], &rfds);
    struct timeval tv = { 0, 10000 };
    CHECK(select(fds[0] + 1, &rfds, NULL, NULL, &tv) == 1 && FD_ISSET(fds[0], &rfds));
    close(fds[0]);
    close(fds[1]);
    return 0;
}
