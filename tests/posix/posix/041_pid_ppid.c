#include "common.h"
#include <sys/wait.h>
#include <unistd.h>
int main(void)
{
    pid_t me = getpid();
    CHECK(me > 0 && getppid() >= 0);
    pid_t child = fork();
    CHECK(child >= 0);
    if (child == 0) {
        CHECK(getppid() == me);
        _exit(0);
    }
    int st = 0;
    CHECK(waitpid(child, &st, 0) == child && WEXITSTATUS(st) == 0);
    return 0;
}
