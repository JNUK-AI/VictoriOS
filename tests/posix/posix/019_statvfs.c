#include "common.h"
#include <fcntl.h>
#include <sys/statvfs.h>
#include <unistd.h>
int main(void)
{
    struct statvfs vfs;
    CHECK(statvfs("/", &vfs) == 0 && vfs.f_bsize > 0UL && vfs.f_blocks > 0UL);
    int fd = open("/tmp", O_RDONLY | O_DIRECTORY);
    CHECK(fd >= 0 && fstatvfs(fd, &vfs) == 0);
    close(fd);
    return 0;
}
