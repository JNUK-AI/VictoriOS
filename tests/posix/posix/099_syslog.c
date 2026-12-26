#include "common.h"
#include <syslog.h>
int main(void) {
    openlog("posix-test", LOG_PID, LOG_USER);
    int prev = setlogmask(LOG_UPTO(LOG_INFO));
    CHECK(prev != 0);
    closelog();
    return 0;
}
