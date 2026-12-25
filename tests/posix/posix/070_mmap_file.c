#include "common.h"
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
int main(void)
{
    const char* path = "/tmp/p_mmap_file.txt";
    int fd           = open(path, O_CREAT | O_RDWR | O_TRUNC, 0644);
    CHECK(fd >= 0 && write(fd, "mapped!", 7U) == 7);
    char* p = (char*)mmap(NULL, 4096U, PROT_READ, MAP_PRIVATE, fd, 0);
    CHECK(p != MAP_FAILED && memcmp(p, "mapped!", 7U) == 0);
    munmap(p, 4096U);
    close(fd);
    unlink(path);
    return 0;
}
