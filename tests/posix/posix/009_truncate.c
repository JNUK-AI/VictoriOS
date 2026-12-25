#include "common.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
int main(void)
{
    const char* p = "/tmp/p_trunc.txt";
    int fd        = open(p, O_CREAT | O_RDWR | O_TRUNC, 0644);
    CHECK(fd >= 0 && write(fd, "1234567890", 10U) == 10);
    CHECK(ftruncate(fd, 4) == 0);
    close(fd);
    struct stat st;
    CHECK(stat(p, &st) == 0 && st.st_size == 4);
    CHECK(truncate(p, 2) == 0 && stat(p, &st) == 0 && st.st_size == 2);
    unlink(p);
    return 0;
}
