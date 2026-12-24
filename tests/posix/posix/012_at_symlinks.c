#include "common.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
int main(void)
{
    int dfd = open("/tmp", O_RDONLY | O_DIRECTORY);
    CHECK(dfd >= 0);
    int fd = openat(dfd, "p_at_t.txt", O_CREAT | O_WRONLY | O_TRUNC, 0644);
    CHECK(fd >= 0);
    close(fd);
    CHECK(symlinkat("p_at_t.txt", dfd, "p_at_l") == 0);
    char buf[64] = { 0 };
    CHECK(readlinkat(dfd, "p_at_l", buf, sizeof(buf) - 1U) > 0 && strcmp(buf, "p_at_t.txt") == 0);
    struct stat st;
    CHECK(fstatat(dfd, "p_at_l", &st, AT_SYMLINK_NOFOLLOW) == 0 && S_ISLNK(st.st_mode));
    unlinkat(dfd, "p_at_l", 0);
    unlinkat(dfd, "p_at_t.txt", 0);
    close(dfd);
    return 0;
}
