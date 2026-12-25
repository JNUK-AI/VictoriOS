#include "common.h"
#include <fcntl.h>
#include <unistd.h>
int main(void)
{
    const char* p = "/tmp/p_sync.txt";
    int fd        = open(p, O_CREAT | O_RDWR | O_TRUNC, 0644);
    CHECK(fd >= 0 && write(fd, "sync", 4U) == 4);
    CHECK(fsync(fd) == 0 && fdatasync(fd) == 0);
    close(fd);
    unlink(p);
    return 0;
}
