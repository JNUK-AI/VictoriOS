#include "common.h"
#include <fcntl.h>
#include <unistd.h>
int main(void)
{
    const char* p = "/tmp/p_creat.txt";
    int fd        = creat(p, 0644);
    CHECK(fd >= 0 && write(fd, "abc", 3U) == 3);
    close(fd);
    fd        = open(p, O_RDONLY);
    char b[4] = { 0 };
    CHECK(fd >= 0 && read(fd, b, 3U) == 3 && strcmp(b, "abc") == 0);
    close(fd);
    unlink(p);
    return 0;
}
