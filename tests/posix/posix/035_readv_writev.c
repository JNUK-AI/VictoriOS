#include "common.h"
#include <fcntl.h>
#include <sys/uio.h>
#include <unistd.h>
int main(void)
{
    const char* p = "/tmp/p_iov.txt";
    int fd        = open(p, O_CREAT | O_RDWR | O_TRUNC, 0644);
    CHECK(fd >= 0);
    char a[]           = "foo";
    char b[]           = "bar";
    struct iovec wv[2] = { { a, 3U }, { b, 3U } };
    CHECK(writev(fd, wv, 2) == 6);
    lseek(fd, 0, SEEK_SET);
    char r1[4] = { 0 }, r2[4] = { 0 };
    struct iovec rv[2] = { { r1, 3U }, { r2, 3U } };
    CHECK(readv(fd, rv, 2) == 6 && strcmp(r1, "foo") == 0 && strcmp(r2, "bar") == 0);
    close(fd);
    unlink(p);
    return 0;
}
