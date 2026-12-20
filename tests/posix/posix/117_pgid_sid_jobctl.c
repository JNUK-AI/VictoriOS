#include "common.h"
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/times.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#ifndef WIFCONTINUED
#define WIFCONTINUED(s) ((s) == 0xffff)
#endif

static void expect_child_ok(pid_t pid)
{
    int status = 0;
    CHECK(waitpid(pid, &status, 0) == pid);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
}

int main(void)
{
    /* Baseline: the test process shares the boot shell's group and session. */
    CHECK(getpgrp() == getpgid(0));
    CHECK(getpgrp() > 0);
    CHECK(getsid(0) > 0);
    CHECK(getsid(getpid()) == getsid(0));

    /* setpgid(0, 0) puts the caller into its own group. */
    pid_t pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        CHECK(setpgid(0, 0) == 0);
        CHECK(getpgid(0) == getpid());
        CHECK(getpgid(getpid()) == getpid());
        /* POSIX: setsid fails with EPERM once the caller is a group leader. */
        errno = 0;
        CHECK(setsid() == -1 && errno == EPERM);
        errno = 0;
        CHECK(setpgid(0, getpid() + 1) == -1 && errno == EPERM);
        _exit(0);
    }
    expect_child_ok(pid);

    /* SIGSTOP / WUNTRACED / SIGCONT / WCONTINUED round trip. */
    pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        CHECK(setpgid(0, 0) == 0);
        for (;;)
            (void)pause(); /* Run until the parent signals this group. */
    }
    int status = 0;
    CHECK(setpgid(pid, pid) == 0);
    CHECK(kill(pid, SIGSTOP) == 0);
    CHECK(waitpid(pid, &status, WUNTRACED) == pid);
    CHECK(WIFSTOPPED(status));
    CHECK(WSTOPSIG(status) == SIGSTOP);
    CHECK(kill(pid, SIGCONT) == 0);
    CHECK(waitpid(pid, &status, WCONTINUED) == pid);
    CHECK(WIFCONTINUED(status));
    CHECK(kill(-pid, SIGTERM) == 0);
    CHECK(waitpid(pid, &status, 0) == pid);
    CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGTERM);

    /* kill(-pgid, sig) reaches every member of the group. */
    pid_t g1 = fork();
    CHECK(g1 >= 0);
    pid_t g2 = fork();
    CHECK(g2 >= 0);
    if (g1 == 0) {
        CHECK(setpgid(0, 0) == 0);
        for (;;)
            (void)pause(); /* Wait for group signal. */
    }
    if (g2 == 0) {
        CHECK(setpgid(0, g1) == 0);
        for (;;)
            (void)pause(); /* Wait for group signal. */
    }
    CHECK(setpgid(g1, g1) == 0);
    CHECK(setpgid(g2, g1) == 0);
    CHECK(getpgid(g2) == g1);
    CHECK(kill(-g1, SIGTERM) == 0);
    int st1 = 0;
    int st2 = 0;
    CHECK(waitpid(g1, &st1, 0) == g1);
    CHECK(waitpid(g2, &st2, 0) == g2);
    CHECK(WIFSIGNALED(st1) && WTERMSIG(st1) == SIGTERM);
    CHECK(WIFSIGNALED(st2) && WTERMSIG(st2) == SIGTERM);

    /* kill(0, sig) targets the caller's own process group only. */
    pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        CHECK(setpgid(0, 0) == 0);
        CHECK(kill(0, SIGTERM) == 0);
        _exit(0); /* Unreachable when the signal is delivered. */
    }
    CHECK(waitpid(pid, &status, 0) == pid);
    CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGTERM);

    /* killpg() is kill(-pgrp, sig). */
    pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        CHECK(setpgid(0, 0) == 0);
        for (;;)
            (void)pause();
    }
    (void)setpgid(pid, pid);
    CHECK(killpg(pid, SIGKILL) == 0);
    CHECK(waitpid(pid, &status, 0) == pid);
    CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL);

    /* Resource accounting: reaped children roll up into RUSAGE_CHILDREN. */
    pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        volatile unsigned long sink = 0U;
        for (long i = 0; i < 200000000L; ++i)
            sink += (unsigned long)i;
        CHECK(sink != 0xdeadbeefUL);
        _exit(3);
    }
    CHECK(waitpid(pid, &status, 0) == pid);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 3);
    struct rusage ru;
    CHECK(getrusage(RUSAGE_CHILDREN, &ru) == 0);
    CHECK(ru.ru_utime.tv_sec + ru.ru_utime.tv_usec + ru.ru_stime.tv_sec + ru.ru_stime.tv_usec
        > 0);
    struct tms tms;
    CHECK(times(&tms) >= 0);
    CHECK(tms.tms_cutime + tms.tms_cstime > 0);

    return 0;
}
