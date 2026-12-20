#include "common.h"
#include <fcntl.h>
#include <unistd.h>
int main(void) {
    int pfd[2];
    CHECK(pipe(pfd) == 0 && isatty(pfd[0]) == 0 && errno == ENOTTY);
    close(pfd[0]);
    close(pfd[1]);
    int tty = open("/dev/console", O_RDWR);
    if (tty >= 0) {
        CHECK(isatty(tty) == 1);
        char buf[64] = { 0 };
        CHECK(ttyname_r(tty, buf, sizeof(buf)) == 0 && strlen(buf) > 0U);
        close(tty);
    }
    return 0;
}
