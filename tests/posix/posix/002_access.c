#include "common.h"
#include <fcntl.h>
#include <unistd.h>
int main(void)
{
    const char* p = "/tmp/p_access.txt";
    int fd        = open(p, O_CREAT | O_WRONLY | O_TRUNC, 0644);
    CHECK(fd >= 0);
    close(fd);
    CHECK(access(p, F_OK) == 0 && access(p, R_OK | W_OK) == 0);
    unlink(p);
    CHECK(access(p, F_OK) == -1 && errno == ENOENT);
    return 0;
}
