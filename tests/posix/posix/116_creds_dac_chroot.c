#include "common.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

static void expect_child_ok(pid_t pid)
{
    int status = 0;
    CHECK(waitpid(pid, &status, 0) == pid);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
}

int main(void)
{
    /* Baseline: the boot shell runs as root. */
    CHECK(getuid() == 0U && geteuid() == 0U);
    CHECK(getgid() == 0U && getegid() == 0U);

    /* Root creates a 0600 root-owned file and a sticky world-writable dir. */
    int fd = open("/tmp/dac_secret.txt", O_CREAT | O_WRONLY | O_TRUNC, 0600);
    CHECK(fd >= 0);
    CHECK(write(fd, "topsecret", 9) == 9);
    CHECK(close(fd) == 0);
    CHECK(mkdir("/tmp/dac_sticky", 01777) == 0);
    fd = open("/tmp/dac_sticky/rootfile", O_CREAT | O_WRONLY, 0644);
    CHECK(fd >= 0);
    CHECK(close(fd) == 0);

    /* Child with dropped privileges faces EACCES and EPERM. */
    pid_t pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        CHECK(setuid(1000U) == 0);
        CHECK(getuid() == 1000U && geteuid() == 1000U);
        errno = 0;
        CHECK(open("/tmp/dac_secret.txt", O_RDONLY) == -1 && errno == EACCES);
        errno = 0;
        CHECK(access("/tmp/dac_secret.txt", R_OK | W_OK) == -1 && errno == EACCES);
        CHECK(access("/tmp/dac_secret.txt", F_OK) == 0);
        errno = 0;
        CHECK(chown("/tmp/dac_secret.txt", 1000U, 100U) == -1 && errno == EPERM);
        errno = 0;
        CHECK(chroot("/tmp") == -1 && errno == EPERM);
        errno = 0;
        CHECK(setuid(0U) == -1 && errno == EPERM);
        errno = 0;
        CHECK(setgroups(1, (gid_t[]) { 10U }) == -1 && errno == EPERM);
        /* Sticky directory: non-owner cannot unlink a root-owned file. */
        errno = 0;
        CHECK(unlink("/tmp/dac_sticky/rootfile") == -1 && errno == EACCES);
        _exit(0);
    }
    expect_child_ok(pid);

    /* Root child: groups round-trip, chown works, chroot contains paths. */
    pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        gid_t groups[3] = { 10U, 20U, 30U };
        CHECK(setgroups(3, groups) == 0);
        gid_t out[4] = { 0U, 0U, 0U, 0U };
        CHECK(getgroups(4, out) == 3);
        CHECK(out[0] == 10U && out[1] == 20U && out[2] == 30U);
        CHECK(getgroups(0, NULL) == 3);
        CHECK(chown("/tmp/dac_secret.txt", 1000U, 100U) == 0);
        struct stat st;
        CHECK(stat("/tmp/dac_secret.txt", &st) == 0);
        CHECK(st.st_uid == 1000U && st.st_gid == 100U);
        CHECK(chmod("/tmp/dac_secret.txt", 0640) == 0);
        CHECK(stat("/tmp/dac_secret.txt", &st) == 0);
        CHECK((st.st_mode & 0777) == 0640);
        /* chroot: absolute and dot-dot paths stay inside the jail. */
        CHECK(chroot("/tmp") == 0);
        char cwd[128] = { 0 };
        CHECK(getcwd(cwd, sizeof(cwd)) != NULL);
        CHECK(strcmp(cwd, "/") == 0);
        errno = 0;
        CHECK(open("/etc/passwd", O_RDONLY) == -1 && errno == ENOENT);
        errno = 0;
        CHECK(open("/../../etc/passwd", O_RDONLY) == -1 && errno == ENOENT);
        CHECK(open("/dac_secret.txt", O_RDONLY) >= 0);
        _exit(0);
    }
    expect_child_ok(pid);

    /* Hostname round-trip as root. */
    char name[64] = { 0 };
    CHECK(gethostname(name, sizeof(name)) == 0);
    CHECK(strcmp(name, "victorios") == 0);
    CHECK(sethostname("victorios-test", 14) == 0);
    memset(name, 0, sizeof(name));
    CHECK(gethostname(name, sizeof(name)) == 0);
    CHECK(strcmp(name, "victorios-test") == 0);
    CHECK(sethostname("victorios", 9) == 0);

    CHECK(unlink("/tmp/dac_sticky/rootfile") == 0);
    CHECK(rmdir("/tmp/dac_sticky") == 0);
    CHECK(unlink("/tmp/dac_secret.txt") == 0);
    return 0;
}
