#include "common.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

int main(void)
{
    /* fsync validates the descriptor: EBADF on a closed fd. */
    errno = 0;
    CHECK(fsync(-1) == -1);
    CHECK(errno == EBADF);
    int probe = open("/tmp/fsync_probe.txt", O_CREAT | O_RDWR | O_TRUNC, 0600);
    CHECK(probe >= 0);
    CHECK(fsync(probe) == 0);
    CHECK(fdatasync(probe) == 0);
    CHECK(close(probe) == 0);
    errno = 0;
    CHECK(fsync(probe) == -1);
    CHECK(errno == EBADF);
    CHECK(unlink("/tmp/fsync_probe.txt") == 0);

    /* Hard links share one inode with accurate nlink and ramdisk dev. */
    int a = open("/tmp/l1", O_CREAT | O_RDWR | O_TRUNC, 0644);
    CHECK(a >= 0);
    CHECK(write(a, "linkdata", 8) == 8);
    CHECK(link("/tmp/l1", "/tmp/l2") == 0);
    struct stat sa, sb;
    CHECK(stat("/tmp/l1", &sa) == 0);
    CHECK(stat("/tmp/l2", &sb) == 0);
    CHECK(sa.st_ino == sb.st_ino);
    CHECK(sa.st_nlink == 2);
    CHECK(sb.st_nlink == 2);
    CHECK(sa.st_dev == 1);
    CHECK(sb.st_dev == 1);
    /* Write through one link is visible through the other. */
    int b = open("/tmp/l2", O_RDWR);
    CHECK(b >= 0);
    CHECK(pwrite(b, "LINK", 4, 0) == 4);
    char rbuf[16] = { 0 };
    CHECK(pread(a, rbuf, 8, 0) == 8);
    CHECK(memcmp(rbuf, "LINKdata", 8) == 0);
    /* Unlinking one name drops nlink but keeps the shared data. */
    CHECK(unlink("/tmp/l1") == 0);
    CHECK(stat("/tmp/l2", &sb) == 0);
    CHECK(sb.st_nlink == 1);
    CHECK(sb.st_size == 8);
    CHECK(close(a) == 0);
    CHECK(close(b) == 0);
    /* Cross-mount link and rename fail with EXDEV when ext2 is mounted at /mnt. */
    struct stat mntSt;
    const int haveExt2 = stat("/mnt", &mntSt) == 0 && mntSt.st_dev == 2;
    if (haveExt2) {
        errno = 0;
        CHECK(link("/tmp/l2", "/mnt/cross_link") == -1);
        CHECK(errno == EXDEV);
        errno = 0;
        CHECK(rename("/tmp/l2", "/mnt/renamed") == -1);
        CHECK(errno == EXDEV);
    }
    CHECK(unlink("/tmp/l2") == 0);

    /* Advisory record locks: contention across processes. */
    int lk = open("/tmp/lock.bin", O_CREAT | O_RDWR | O_TRUNC, 0644);
    CHECK(lk >= 0);
    struct flock fl;
    memset(&fl, 0, sizeof(fl));
    fl.l_type   = F_WRLCK;
    fl.l_whence = SEEK_SET;
    fl.l_start  = 0;
    fl.l_len    = 0;
    CHECK(fcntl(lk, F_SETLK, &fl) == 0);
    /* F_GETLK from the same process sees no conflict. */
    memset(&fl, 0, sizeof(fl));
    fl.l_type   = F_WRLCK;
    fl.l_whence = SEEK_SET;
    fl.l_start  = 0;
    fl.l_len    = 0;
    CHECK(fcntl(lk, F_GETLK, &fl) == 0);
    CHECK(fl.l_type == F_UNLCK);

    pid_t pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        /* Child holds an inherited fd but not the parent's lock. */
        struct flock cfl;
        memset(&cfl, 0, sizeof(cfl));
        cfl.l_type   = F_WRLCK;
        cfl.l_whence = SEEK_SET;
        cfl.l_start  = 0;
        cfl.l_len    = 0;
        errno        = 0;
        if (fcntl(lk, F_SETLK, &cfl) == 0)
            _exit(2); /* must conflict */
        if (errno != EAGAIN)
            _exit(3);
        /* F_GETLK reports the conflicting owner. */
        memset(&cfl, 0, sizeof(cfl));
        cfl.l_type   = F_WRLCK;
        cfl.l_whence = SEEK_SET;
        cfl.l_start  = 0;
        cfl.l_len    = 0;
        if (fcntl(lk, F_GETLK, &cfl) != 0)
            _exit(4);
        if (cfl.l_type != F_WRLCK)
            _exit(5);
        if (cfl.l_pid != getppid())
            _exit(6);
        /* Partial unlock by the parent frees the tail range only. */
        _exit(0);
    }
    int wstatus = 0;
    CHECK(waitpid(pid, &wstatus, 0) == pid);
    CHECK(WIFEXITED(wstatus) && WEXITSTATUS(wstatus) == 0);

    /* Unlock the whole file; a new child can then lock it. */
    memset(&fl, 0, sizeof(fl));
    fl.l_type   = F_UNLCK;
    fl.l_whence = SEEK_SET;
    fl.l_start  = 0;
    fl.l_len    = 0;
    CHECK(fcntl(lk, F_SETLK, &fl) == 0);
    pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        struct flock cfl;
        memset(&cfl, 0, sizeof(cfl));
        cfl.l_type   = F_WRLCK;
        cfl.l_whence = SEEK_SET;
        cfl.l_start  = 0;
        cfl.l_len    = 0;
        if (fcntl(lk, F_SETLK, &cfl) != 0)
            _exit(7);
        _exit(0);
    }
    CHECK(waitpid(pid, &wstatus, 0) == pid);
    CHECK(WIFEXITED(wstatus) && WEXITSTATUS(wstatus) == 0);

    /* Closing any descriptor releases the process locks on that file. */
    memset(&fl, 0, sizeof(fl));
    fl.l_type   = F_WRLCK;
    fl.l_whence = SEEK_SET;
    fl.l_start  = 0;
    fl.l_len    = 0;
    CHECK(fcntl(lk, F_SETLK, &fl) == 0);
    CHECK(close(lk) == 0);
    lk = open("/tmp/lock.bin", O_RDWR);
    CHECK(lk >= 0);
    pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        struct flock cfl;
        memset(&cfl, 0, sizeof(cfl));
        cfl.l_type   = F_WRLCK;
        cfl.l_whence = SEEK_SET;
        cfl.l_start  = 0;
        cfl.l_len    = 0;
        if (fcntl(lk, F_SETLK, &cfl) != 0)
            _exit(8); /* close released the lock */
        _exit(0);
    }
    CHECK(waitpid(pid, &wstatus, 0) == pid);
    CHECK(WIFEXITED(wstatus) && WEXITSTATUS(wstatus) == 0);
    CHECK(close(lk) == 0);
    CHECK(unlink("/tmp/lock.bin") == 0);

    /* POSIX TZ rules drive localtime, mktime, and tzset globals. */
    CHECK(setenv("TZ", "EST5EDT,M3.2.0/2,M11.1.0/2", 1) == 0);
    tzset();
    CHECK(daylight == 1);
    CHECK(strcmp(tzname[0], "EST") == 0);
    CHECK(strcmp(tzname[1], "EDT") == 0);
    CHECK(timezone == 18000L);
    /* 2026-06-21 00:00:00Z is 2026-06-20 20:00:00 EDT. */
    time_t summer = (time_t)1782000000;
    struct tm tmv;
    CHECK(localtime_r(&summer, &tmv) != NULL);
    CHECK(tmv.tm_isdst == 1);
    CHECK(tmv.tm_hour == 20);
    CHECK(tmv.tm_mday == 20);
    CHECK(tmv.tm_gmtoff == -14400L);
    CHECK(strcmp(tmv.tm_zone, "EDT") == 0);
    /* 2026-01-01 00:00:00Z is 2025-12-31 19:00:00 EST. */
    time_t winter = (time_t)1767225600;
    CHECK(localtime_r(&winter, &tmv) != NULL);
    CHECK(tmv.tm_isdst == 0);
    CHECK(tmv.tm_hour == 19);
    CHECK(tmv.tm_mday == 31);
    CHECK(tmv.tm_year == 125);
    /* mktime resolves local 2026-06-21 12:00:00 EDT to 16:00:00Z. */
    memset(&tmv, 0, sizeof(tmv));
    tmv.tm_year  = 126;
    tmv.tm_mon   = 5;
    tmv.tm_mday  = 21;
    tmv.tm_hour  = 12;
    tmv.tm_isdst = -1;
    time_t back  = mktime(&tmv);
    CHECK(back == (time_t)1782057600);
    CHECK(tmv.tm_isdst == 1);
    /* strftime renders the zone name and numeric offset. */
    char zbuf[32] = { 0 };
    CHECK(strftime(zbuf, sizeof(zbuf), "%Z %z", &tmv) > 0);
    CHECK(strcmp(zbuf, "EDT -0400") == 0);
    /* UTC restores zero offset behavior. */
    CHECK(setenv("TZ", "UTC0", 1) == 0);
    tzset();
    CHECK(daylight == 0);
    CHECK(timezone == 0L);
    CHECK(localtime_r(&summer, &tmv) != NULL);
    CHECK(tmv.tm_hour == 0);
    CHECK(tmv.tm_isdst == 0);

    return 0;
}
