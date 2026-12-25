#include "common.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
int main(void)
{
    const char* p = "/tmp/p_chmod.txt";
    int fd        = open(p, O_CREAT | O_WRONLY | O_TRUNC, 0644);
    CHECK(fd >= 0);
    CHECK(fchmod(fd, 0600) == 0);
    CHECK(fchown(fd, 0U, 0U) == 0);
    close(fd);
    CHECK(chmod(p, 0755) == 0 && chown(p, 0U, 0U) == 0);
    struct stat st;
    CHECK(stat(p, &st) == 0 && (st.st_mode & 0777) == 0755);
    unlink(p);
    return 0;
}
