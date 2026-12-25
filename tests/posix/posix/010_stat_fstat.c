#include "common.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
int main(void)
{
    const char* p = "/tmp/p_stat.txt";
    int fd        = open(p, O_CREAT | O_RDWR | O_TRUNC, 0644);
    CHECK(fd >= 0 && write(fd, "abc", 3U) == 3);
    struct stat st1, st2;
    CHECK(fstat(fd, &st1) == 0 && S_ISREG(st1.st_mode) && st1.st_size == 3);
    close(fd);
    CHECK(stat(p, &st2) == 0 && st2.st_ino == st1.st_ino);
    unlink(p);
    return 0;
}
