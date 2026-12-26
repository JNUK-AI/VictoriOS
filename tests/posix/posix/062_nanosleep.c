#include "common.h"
#include <time.h>
#include <unistd.h>
int main(void) {
    struct timespec ts = { 0, 10000000L };
    CHECK(nanosleep(&ts, NULL) == 0);
    CHECK(usleep(1000) == 0);
    return 0;
}
