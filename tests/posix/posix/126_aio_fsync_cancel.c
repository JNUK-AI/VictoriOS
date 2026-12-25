#include "common.h"
#include <aio.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

int main(void)
{
    const char* p = "/tmp/p_aio2.txt";
    int fd        = open(p, O_CREAT | O_RDWR | O_TRUNC, 0644);
    CHECK(fd >= 0);

    struct aiocb cb = { 0 };
    cb.aio_fildes   = fd;
    errno           = 0;
    CHECK(aio_fsync(999, &cb) == -1 && errno == EINVAL);
    CHECK(aio_fsync(O_SYNC, &cb) == 0);
    CHECK(aio_error(&cb) == EINPROGRESS || aio_error(&cb) == 0);
    const struct aiocb* l[1] = { &cb };
    CHECK(aio_suspend(l, 1, NULL) == 0);
    CHECK(aio_error(&cb) == 0);
    CHECK(aio_cancel(fd, &cb) == AIO_ALLDONE);

    char tx[]          = "x";
    struct aiocb wcb   = { 0 };
    wcb.aio_fildes     = fd;
    wcb.aio_buf        = tx;
    wcb.aio_nbytes     = 1U;
    wcb.aio_lio_opcode = LIO_WRITE;
    CHECK(aio_write(&wcb) == 0);
    const int crc = aio_cancel(fd, &wcb);
    CHECK(crc == AIO_CANCELED || crc == AIO_ALLDONE || crc == AIO_NOTCANCELED);
    CHECK(aio_suspend(l, 1, NULL) == 0 || aio_error(&wcb) == 0);

    close(fd);
    unlink(p);
    return 0;
}
