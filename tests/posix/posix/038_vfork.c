#include "common.h"
#include <sys/wait.h>
#include <unistd.h>
int main(void)
{
    pid_t pid = vfork();
    CHECK(pid >= 0);
    if (pid == 0)
        _exit(7);
    int st = 0;
    CHECK(waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 7);
    return 0;
}
