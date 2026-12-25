#include "common.h"
#include <fcntl.h>
#include <unistd.h>
int main(void)
{
    const char* p = "/tmp/p_lseek.txt";
    int fd        = open(p, O_CREAT | O_RDWR | O_TRUNC, 0644);
    CHECK(fd >= 0 && write(fd, "abcdef", 6U) == 6);
    CHECK(lseek(fd, -2, SEEK_END) == 4);
    char c = 0;
    CHECK(read(fd, &c, 1U) == 1 && c == 'e');
    close(fd);
    unlink(p);
    return 0;
}
