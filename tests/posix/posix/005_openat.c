#include "common.h"
#include <fcntl.h>
#include <unistd.h>
int main(void)
{
    int dfd = open("/tmp", O_RDONLY | O_DIRECTORY);
    CHECK(dfd >= 0);
    int fd = openat(dfd, "p_openat.txt", O_CREAT | O_RDWR | O_TRUNC, 0644);
    CHECK(fd >= 0 && write(fd, "ok", 2U) == 2);
    close(fd);
    unlinkat(dfd, "p_openat.txt", 0);
    close(dfd);
    return 0;
}
