#include "common.h"
#include <termios.h>
int main(void) {
    struct termios t;
    memset(&t, 0, sizeof(t));
    CHECK(cfsetispeed(&t, B115200) == 0 && cfgetispeed(&t) == B115200);
    CHECK(cfsetospeed(&t, B38400) == 0 && cfgetospeed(&t) == B38400);
    cfmakeraw(&t);
    CHECK((t.c_lflag & ICANON) == 0U && (t.c_lflag & ECHO) == 0U);
    return 0;
}
