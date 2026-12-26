#include "common.h"
#include <fcntl.h>
#include <unistd.h>
int main(void) {
    int dfd = open("/tmp", O_RDONLY | O_DIRECTORY);
    CHECK(dfd >= 0);
    int fd = openat(dfd, "p_faccessat.txt", O_CREAT | O_WRONLY | O_TRUNC, 0644);
    CHECK(fd >= 0);
    close(fd);
    CHECK(faccessat(dfd, "p_faccessat.txt", F_OK, 0) == 0);
    unlinkat(dfd, "p_faccessat.txt", 0);
    close(dfd);
    return 0;
}
