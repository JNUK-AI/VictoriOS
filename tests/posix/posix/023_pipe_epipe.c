#include "common.h"
#include <signal.h>
#include <unistd.h>
int main(void) {
    signal(SIGPIPE, SIG_IGN);
    int fds[2];
    CHECK(pipe(fds) == 0);
    close(fds[0]);
    CHECK(write(fds[1], "x", 1U) == -1 && errno == EPIPE);
    close(fds[1]);
    return 0;
}
