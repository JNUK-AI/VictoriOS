#include "common.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
int main(void)
{
    CHECK(mkdir("/tmp/p_dir1", 0755) == 0);
    int dfd = open("/tmp", O_RDONLY | O_DIRECTORY);
    CHECK(dfd >= 0 && mkdirat(dfd, "p_dir2", 0755) == 0);
    CHECK(rmdir("/tmp/p_dir1") == 0 && unlinkat(dfd, "p_dir2", AT_REMOVEDIR) == 0);
    close(dfd);
    return 0;
}
