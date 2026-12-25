#include "common.h"
#include <fcntl.h>
#include <unistd.h>
int main(void)
{
    const char* p = "/tmp/p_dprintf.txt";
    int fd        = open(p, O_CREAT | O_RDWR | O_TRUNC, 0644);
    CHECK(fd >= 0 && dprintf(fd, "a=%d,", 5) == 4 && dprintf(fd, "b=%s", "hi") == 4);
    lseek(fd, 0, SEEK_SET);
    char buf[16] = { 0 };
    CHECK(read(fd, buf, 8U) == 8 && strcmp(buf, "a=5,b=hi") == 0);
    close(fd);
    unlink(p);
    return 0;
}
