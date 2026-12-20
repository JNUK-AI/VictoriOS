#include "common.h"
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
int main(void) {
    pid_t pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        char* argv[] = { "true", NULL };
        execve("/bin/true", argv, environ);
        _exit(127);
    }
    int st = 0;
    CHECK(waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0);
    return 0;
}
