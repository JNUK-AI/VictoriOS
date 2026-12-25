#include "common.h"
#include <pthread.h>
#include <sys/wait.h>
#include <unistd.h>
static int g_prep = 0, g_par = 0, g_chi = 0;
static void on_prep(void)
{
    g_prep = 1;
}
static void on_par(void)
{
    g_par = 1;
}
static void on_chi(void)
{
    g_chi = 1;
}
int main(void)
{
    CHECK(pthread_atfork(on_prep, on_par, on_chi) == 0);
    pid_t pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        _exit((g_prep == 1 && g_chi == 1) ? 0 : 2);
    }
    int st = 0;
    CHECK(waitpid(pid, &st, 0) == pid && WEXITSTATUS(st) == 0 && g_prep == 1 && g_par == 1);
    return 0;
}
