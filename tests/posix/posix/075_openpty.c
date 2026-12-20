#include "common.h"
#include <pty.h>
#include <unistd.h>
int main(void) {
    int m = -1, s = -1;
    char name[64] = { 0 };
    CHECK(openpty(&m, &s, name, NULL, NULL) == 0 && m >= 0 && s >= 0);
    CHECK(isatty(s) == 1 && strlen(name) > 0U);
    close(s);
    close(m);
    return 0;
}
