#include "common.h"
#include <pty.h>
#include <sys/wait.h>
#include <unistd.h>
int main(void)
{
    int m     = -1;
    pid_t pid = forkpty(&m, NULL, NULL, NULL);
    CHECK(pid >= 0);
    if (pid == 0) {
        write(STDOUT_FILENO, "pty\n", 4U);
        _exit(0);
    }
    char b[16] = { 0 };
    ssize_t n  = -1;
    do {
        n = read(m, b, 4U);
    } while (n < 0 && errno == EINTR);
    CHECK(n > 0);
    int st = 0;
    CHECK(waitpid(pid, &st, 0) == pid && WEXITSTATUS(st) == 0);
    close(m);
    return 0;
}
