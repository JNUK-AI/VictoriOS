#include "common.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
int main(void)
{
    const char* target = "/tmp/p_sym_tgt.txt";
    const char* linkp  = "/tmp/p_sym_lnk";
    int fd             = open(target, O_CREAT | O_WRONLY | O_TRUNC, 0644);
    CHECK(fd >= 0);
    close(fd);
    CHECK(symlink(target, linkp) == 0);
    struct stat lst;
    CHECK(lstat(linkp, &lst) == 0 && S_ISLNK(lst.st_mode));
    char buf[64] = { 0 };
    ssize_t n    = readlink(linkp, buf, sizeof(buf) - 1U);
    CHECK(n > 0 && strcmp(buf, target) == 0);
    unlink(linkp);
    unlink(target);
    return 0;
}
