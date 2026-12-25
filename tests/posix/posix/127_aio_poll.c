#include "common.h"
#include <aio.h>
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

int main(void)
{
    const char* p = "/tmp/p_aio3.txt";
    int fd        = open(p, O_CREAT | O_RDWR | O_TRUNC, 0644);
    CHECK(fd >= 0);
    char wbuf[1024];
    for (int i = 0; i < 4; ++i)
        memset(&wbuf[i * 256], i + 1, 256);
    CHECK(write(fd, wbuf, sizeof(wbuf)) == (ssize_t)sizeof(wbuf));

    char rbuf[256]  = { 0 };
    struct aiocb cb = { 0 };
    cb.aio_fildes   = fd;
    cb.aio_buf      = rbuf;
    cb.aio_nbytes   = sizeof(rbuf);
    cb.aio_offset   = 512;
    CHECK(aio_read(&cb) == 0);

    struct timespec ts = { 0, 10000000L };
    int err            = EINPROGRESS;
    int spins          = 0;
    do {
        CHECK(nanosleep(&ts, NULL) == 0);
        err = aio_error(&cb);
        ++spins;
    } while (err == EINPROGRESS && spins < 1000);
    CHECK(err == 0);
    CHECK(aio_return(&cb) == (ssize_t)sizeof(rbuf));
    CHECK(memcmp(&wbuf[512], rbuf, sizeof(rbuf)) == 0);
    close(fd);
    unlink(p);
    return 0;
}
