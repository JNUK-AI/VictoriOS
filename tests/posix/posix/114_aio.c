#include "common.h"
#include <aio.h>
#include <fcntl.h>
#include <unistd.h>
int main(void)
{
    const char* p = "/tmp/p_aio.txt";
    int fd        = open(p, O_CREAT | O_RDWR | O_TRUNC, 0644);
    CHECK(fd >= 0);
    char tx[]             = "async-io";
    struct aiocb wcb      = { 0 };
    wcb.aio_fildes        = fd;
    wcb.aio_buf           = tx;
    wcb.aio_nbytes        = 8U;
    wcb.aio_lio_opcode    = LIO_WRITE;
    struct aiocb* list[1] = { &wcb };
    CHECK(lio_listio(LIO_WAIT, list, 1, NULL) == 0);
    CHECK(aio_error(&wcb) == 0 && aio_return(&wcb) == 8);
    char rx[16]               = { 0 };
    struct aiocb rcb          = { 0 };
    rcb.aio_fildes            = fd;
    rcb.aio_buf               = rx;
    rcb.aio_nbytes            = 8U;
    const struct aiocb* rl[1] = { &rcb };
    CHECK(aio_read(&rcb) == 0 && aio_suspend(rl, 1, NULL) == 0 && strcmp(rx, "async-io") == 0);
    close(fd);
    unlink(p);
    return 0;
}
