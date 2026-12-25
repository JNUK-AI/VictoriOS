#include "common.h"
#include <fcntl.h>
#include <unistd.h>
int main(void)
{
    const char* p = "/tmp/p_rw.txt";
    int fd        = open(p, O_CREAT | O_RDWR | O_TRUNC, 0644);
    CHECK(fd >= 0 && write(fd, "hello", 5U) == 5);
    CHECK(lseek(fd, 0, SEEK_SET) == 0);
    char buf[8] = { 0 };
    CHECK(read(fd, buf, 5U) == 5 && strcmp(buf, "hello") == 0);
    close(fd);
    unlink(p);
    return 0;
}
