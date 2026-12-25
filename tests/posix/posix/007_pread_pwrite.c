#include "common.h"
#include <fcntl.h>
#include <unistd.h>
int main(void)
{
    const char* p = "/tmp/p_pread.txt";
    int fd        = open(p, O_CREAT | O_RDWR | O_TRUNC, 0644);
    CHECK(fd >= 0 && pwrite(fd, "0123456789", 10U, 0) == 10);
    char buf[5] = { 0 };
    CHECK(pread(fd, buf, 4U, 4) == 4 && strcmp(buf, "4567") == 0);
    CHECK(lseek(fd, 0, SEEK_CUR) == 0);
    close(fd);
    unlink(p);
    return 0;
}
