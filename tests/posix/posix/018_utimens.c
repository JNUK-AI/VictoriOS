#include "common.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>
int main(void)
{
    const char* p = "/tmp/p_utime.txt";
    int fd        = open(p, O_CREAT | O_WRONLY | O_TRUNC, 0644);
    CHECK(fd >= 0);
    struct timespec ts[2] = { { 1000, 0 }, { 2000, 0 } };
    CHECK(futimens(fd, ts) == 0);
    close(fd);
    struct stat st;
    CHECK(stat(p, &st) == 0 && st.st_mtime == 2000);
    struct utimbuf ub = { 3000, 4000 };
    CHECK(utime(p, &ub) == 0 && stat(p, &st) == 0 && st.st_mtime == 4000);
    unlink(p);
    return 0;
}
