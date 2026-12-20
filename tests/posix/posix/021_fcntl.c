#include "common.h"
#include <fcntl.h>
#include <unistd.h>
int main(void) {
    int pfd[2];
    CHECK(pipe(pfd) == 0);
    CHECK(fcntl(pfd[0], F_SETFD, FD_CLOEXEC) == 0);
    CHECK((fcntl(pfd[0], F_GETFD) & FD_CLOEXEC) != 0);
    int fl = fcntl(pfd[0], F_GETFL);
    CHECK(fl >= 0 && fcntl(pfd[0], F_SETFL, fl | O_NONBLOCK) == 0);
    CHECK((fcntl(pfd[0], F_GETFL) & O_NONBLOCK) != 0);
    int d = fcntl(pfd[0], F_DUPFD_CLOEXEC, 30);
    CHECK(d >= 30 && (fcntl(d, F_GETFD) & FD_CLOEXEC) != 0);
    close(d);
    close(pfd[0]);
    close(pfd[1]);
    return 0;
}
