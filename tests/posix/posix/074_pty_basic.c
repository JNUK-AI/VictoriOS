#include "common.h"
#include <fcntl.h>
#include <pty.h>
#include <unistd.h>
int main(void) {
    int m = posix_openpt(O_RDWR | O_NOCTTY);
    CHECK(m >= 0 && grantpt(m) == 0 && unlockpt(m) == 0);
    char sname[64];
    CHECK(ptsname_r(m, sname, sizeof(sname)) == 0);
    int s = open(sname, O_RDWR | O_NOCTTY);
    CHECK(s >= 0 && isatty(s) == 1);
    CHECK(write(m, "hi\r", 3U) == 3);
    char b[8] = { 0 };
    CHECK(read(s, b, 3U) == 3 && strcmp(b, "hi\n") == 0);
    close(s);
    close(m);
    return 0;
}
