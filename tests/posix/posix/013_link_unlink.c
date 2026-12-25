#include "common.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
int main(void)
{
    const char* p1 = "/tmp/p_hl1.txt";
    const char* p2 = "/tmp/p_hl2.txt";
    int fd         = open(p1, O_CREAT | O_WRONLY | O_TRUNC, 0644);
    CHECK(fd >= 0 && write(fd, "xy", 2U) == 2);
    close(fd);
    CHECK(link(p1, p2) == 0);
    CHECK(unlink(p1) == 0);
    struct stat st;
    CHECK(stat(p2, &st) == 0 && st.st_size == 2);
    unlink(p2);
    return 0;
}
