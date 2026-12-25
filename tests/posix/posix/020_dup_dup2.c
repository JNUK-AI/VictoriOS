#include "common.h"
#include <fcntl.h>
#include <unistd.h>
int main(void)
{
    const char* p = "/tmp/p_dup.txt";
    int fd        = open(p, O_CREAT | O_RDWR | O_TRUNC, 0644);
    CHECK(fd >= 0);
    int d1 = dup(fd);
    int d2 = dup2(fd, 42);
    CHECK(d1 >= 0 && d2 == 42);
    CHECK(write(d1, "ab", 2U) == 2);
    CHECK(lseek(d2, 2, SEEK_SET) == 2 && write(d2, "cd", 2U) == 2);
    lseek(fd, 0, SEEK_SET);
    char b[8] = { 0 };
    CHECK(read(fd, b, 4U) == 4 && strcmp(b, "abcd") == 0);
    close(d2);
    close(d1);
    close(fd);
    unlink(p);
    return 0;
}
