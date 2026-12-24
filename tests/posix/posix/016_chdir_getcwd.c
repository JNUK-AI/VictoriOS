#include "common.h"
#include <fcntl.h>
#include <unistd.h>
int main(void)
{
    char orig[256];
    CHECK(getcwd(orig, sizeof(orig)) != NULL);
    CHECK(chdir("/tmp") == 0);
    char cur[256];
    CHECK(getcwd(cur, sizeof(cur)) != NULL && strcmp(cur, "/tmp") == 0);
    int dfd = open("/", O_RDONLY | O_DIRECTORY);
    CHECK(dfd >= 0 && fchdir(dfd) == 0);
    close(dfd);
    CHECK(chdir(orig) == 0);
    return 0;
}
