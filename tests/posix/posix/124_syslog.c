#include "common.h"
#include <fcntl.h>
#include <string.h>
#include <syslog.h>
#include <unistd.h>

int main(void)
{
    const int prev = setlogmask(LOG_MASK(LOG_ERR));
    CHECK(prev == 0xFF);
    CHECK(setlogmask(0) == LOG_MASK(LOG_ERR)); /* query keeps mask */
    CHECK(setlogmask(LOG_MASK(LOG_ERR)) == LOG_MASK(LOG_ERR));

    openlog("vtest", LOG_PID, LOG_USER);
    syslog(LOG_DEBUG, "filtered-out-message");
    syslog(LOG_ERR, "visible-marker-message");
    closelog();

    int fd = open("/var/log/messages", O_RDONLY);
    CHECK(fd >= 0);
    char buf[4096]  = { 0 };
    const ssize_t n = read(fd, buf, sizeof(buf) - 1U);
    close(fd);
    CHECK(n > 0);
    CHECK(strstr(buf, "visible-marker-message") != NULL);
    CHECK(strstr(buf, "filtered-out-message") == NULL);
    CHECK(strstr(buf, "vtest[") != NULL);
    return 0;
}
