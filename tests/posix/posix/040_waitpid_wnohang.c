#include "common.h"
#include <sys/wait.h>
#include <unistd.h>
int main(void)
{
    pid_t pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        usleep(30000);
        _exit(0);
    }
    int st   = 0;
    pid_t rc = waitpid(pid, &st, WNOHANG);
    CHECK(rc == 0 || rc == pid);
    if (rc == 0)
        CHECK(waitpid(pid, &st, 0) == pid);
    return 0;
}
