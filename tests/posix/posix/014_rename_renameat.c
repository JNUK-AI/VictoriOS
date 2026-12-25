#include "common.h"
#include <fcntl.h>
#include <unistd.h>
int main(void)
{
    const char* p1 = "/tmp/p_ren1.txt";
    const char* p2 = "/tmp/p_ren2.txt";
    const char* p3 = "/tmp/p_ren3.txt";
    int fd         = open(p1, O_CREAT | O_WRONLY | O_TRUNC, 0644);
    CHECK(fd >= 0);
    close(fd);
    CHECK(rename(p1, p2) == 0 && access(p1, F_OK) == -1 && access(p2, F_OK) == 0);
    int dfd = open("/tmp", O_RDONLY | O_DIRECTORY);
    CHECK(renameat(dfd, "p_ren2.txt", dfd, "p_ren3.txt") == 0);
    CHECK(access(p3, F_OK) == 0);
    unlink(p3);
    close(dfd);
    return 0;
}
