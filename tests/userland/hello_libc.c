#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <link.h>
#include <netinet/in.h>
#include <poll.h>
#include <pty.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/fb.h>
#include <sys/input.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

static int test_sockets(void)
{
    // 1. AF_INET TCP loopback + getsockname/getpeername/setsockopt/getsockopt
    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0)
        return 10;
    int reuse = 1;
    if (setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) != 0)
        return 11;
    struct sockaddr_in addr = { 0 };
    addr.sin_family         = AF_INET;
    addr.sin_addr.s_addr    = htonl(INADDR_LOOPBACK);
    addr.sin_port           = htons(18080);
    if (bind(srv, (struct sockaddr*)&addr, sizeof(addr)) != 0 || listen(srv, 4) != 0)
        return 12;

    int cli = socket(AF_INET, SOCK_STREAM, 0);
    if (cli < 0 || connect(cli, (struct sockaddr*)&addr, sizeof(addr)) != 0)
        return 13;
    struct sockaddr_in peer = { 0 };
    socklen_t plen          = sizeof(peer);
    int acc                 = accept(srv, (struct sockaddr*)&peer, &plen);
    if (acc < 0)
        return 14;

    if (send(cli, "tcp!", 4, 0) != 4)
        return 15;
    char rbuf[8] = { 0 };
    if (recv(acc, rbuf, sizeof(rbuf), 0) != 4 || memcmp(rbuf, "tcp!", 4) != 0)
        return 16;
    struct sockaddr_in pname = { 0 };
    socklen_t pnlen          = sizeof(pname);
    if (getpeername(cli, (struct sockaddr*)&pname, &pnlen) != 0 || ntohs(pname.sin_port) != 18080)
        return 17;
    int stype      = 0;
    socklen_t slen = sizeof(stype);
    if (getsockopt(cli, SOL_SOCKET, SO_TYPE, &stype, &slen) != 0 || stype != SOCK_STREAM)
        return 18;
    close(acc);
    close(cli);
    close(srv);

    // 2. AF_INET UDP sendto/recvfrom with source address
    int usrv = socket(AF_INET, SOCK_DGRAM, 0);
    int ucli = socket(AF_INET, SOCK_DGRAM, 0);
    if (usrv < 0 || ucli < 0)
        return 19;
    struct sockaddr_in uaddr = { 0 };
    uaddr.sin_family         = AF_INET;
    uaddr.sin_addr.s_addr    = htonl(INADDR_LOOPBACK);
    uaddr.sin_port           = htons(18081);
    if (bind(usrv, (struct sockaddr*)&uaddr, sizeof(uaddr)) != 0)
        return 20;
    if (sendto(ucli, "udp!", 4, 0, (struct sockaddr*)&uaddr, sizeof(uaddr)) != 4)
        return 21;
    struct sockaddr_in usrc = { 0 };
    socklen_t uslen         = sizeof(usrc);
    memset(rbuf, 0, sizeof(rbuf));
    if (recvfrom(usrv, rbuf, sizeof(rbuf), 0, (struct sockaddr*)&usrc, &uslen) != 4 || memcmp(rbuf, "udp!", 4) != 0
        || usrc.sin_addr.s_addr != htonl(INADDR_LOOPBACK))
        return 22;
    close(ucli);
    close(usrv);

    // 3. AF_UNIX socketpair
    int sp[2] = { -1, -1 };
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sp) != 0)
        return 23;
    if (send(sp[0], "ux", 2, 0) != 2 || recv(sp[1], rbuf, sizeof(rbuf), 0) != 2 || memcmp(rbuf, "ux", 2) != 0)
        return 24;
    close(sp[0]);
    close(sp[1]);

    // 4. Raw ICMP Echo Request/Reply over e1000 to QEMU SLIRP gateway 10.0.2.2
    int raw = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
    if (raw < 0)
        return 25;
    struct timeval rto = { 2, 0 };
    if (setsockopt(raw, SOL_SOCKET, SO_RCVTIMEO, &rto, sizeof(rto)) != 0) {
        close(raw);
        return 26;
    }
    struct sockaddr_in gw     = { 0 };
    gw.sin_family             = AF_INET;
    gw.sin_addr.s_addr        = htonl(0x0A000202U);
    unsigned char icmpReq[12] = { 8, 0, 0, 0, 0x12, 0x34, 0, 1, 't', 'e', 's', 't' };
    uint32_t sum              = 0;
    for (size_t i = 0; i < sizeof(icmpReq); i += 2)
        sum += ((uint32_t)icmpReq[i] << 8U) | icmpReq[i + 1];
    sum = (sum >> 16U) + (sum & 0xFFFFU);
    sum += (sum >> 16U);
    uint16_t csum = (uint16_t)(~sum & 0xFFFFU);
    icmpReq[2]    = (unsigned char)(csum >> 8U);
    icmpReq[3]    = (unsigned char)(csum & 0xFFU);

    if (sendto(raw, icmpReq, sizeof(icmpReq), 0, (struct sockaddr*)&gw, sizeof(gw)) != (ssize_t)sizeof(icmpReq)) {
        close(raw);
        return 27;
    }
    unsigned char icmpRep[128] = { 0 };
    struct sockaddr_in rsrc    = { 0 };
    socklen_t rslen            = sizeof(rsrc);
    ssize_t rbytes             = recvfrom(raw, icmpRep, sizeof(icmpRep), 0, (struct sockaddr*)&rsrc, &rslen);
    close(raw);
    if (rbytes < 28 || icmpRep[20] != 0 || ntohl(rsrc.sin_addr.s_addr) != 0x0A000202U)
        return 28;

    printf("[VICTORIOS] Net ping 10.0.2.2: OK\n");
    printf("[VICTORIOS] Net socket smoke: OK\n");
    return 0;
}

static int test_ext2_storage(void)
{
    struct statvfs vfs = { 0 };
    if (statvfs("/mnt", &vfs) != 0 || vfs.f_bsize == 0 || vfs.f_blocks == 0)
        return 30;

    if (mkdir("/mnt/smoke_dir", 0755) != 0)
        return 31;
    if (symlink("/mnt/persist.txt", "/mnt/smoke_dir/link") != 0)
        return 32;
    char lbuf[64] = { 0 };
    ssize_t llen  = readlink("/mnt/smoke_dir/link", lbuf, sizeof(lbuf) - 1U);
    if (llen != 16 || memcmp(lbuf, "/mnt/persist.txt", 16) != 0)
        return 33;

    // Write and read back > 12 KiB to exercise singly-indirect block allocation.
    int bfd = open("/mnt/smoke_dir/big.bin", O_CREAT | O_RDWR | O_TRUNC, 0644);
    if (bfd < 0)
        return 34;
    static unsigned char big[14336];
    static unsigned char chk[14336];
    for (size_t i = 0; i < sizeof(big); ++i)
        big[i] = (unsigned char)((i * 29U + 5U) & 0xFFU);
    size_t woff = 0;
    while (woff < sizeof(big)) {
        ssize_t w = write(bfd, big + woff, sizeof(big) - woff);
        if (w <= 0) {
            close(bfd);
            return 35;
        }
        woff += (size_t)w;
    }
    if (lseek(bfd, 0, SEEK_SET) != 0) {
        close(bfd);
        return 36;
    }
    size_t roff = 0;
    while (roff < sizeof(chk)) {
        ssize_t r = read(bfd, chk + roff, sizeof(chk) - roff);
        if (r <= 0) {
            close(bfd);
            return 37;
        }
        roff += (size_t)r;
    }
    close(bfd);
    if (memcmp(big, chk, sizeof(big)) != 0)
        return 38;

    if (unlink("/mnt/smoke_dir/big.bin") != 0 || unlink("/mnt/smoke_dir/link") != 0 || rmdir("/mnt/smoke_dir") != 0)
        return 39;

    int pfd = open("/mnt/persist.txt", O_CREAT | O_WRONLY | O_TRUNC, 0644);
    if (pfd < 0)
        return 40;
    static const char kPersistMsg[] = "victorios-ext2-persist-ok\n";
    if (write(pfd, kPersistMsg, sizeof(kPersistMsg) - 1U) != (ssize_t)(sizeof(kPersistMsg) - 1U)) {
        close(pfd);
        return 41;
    }
    if (fsync(pfd) != 0) {
        close(pfd);
        return 42;
    }
    close(pfd);
    sync();

    printf("[VICTORIOS] Ext2 storage smoke: OK\n");
    return 0;
}

static int test_hardware_rtc(void)
{
    int fd = open("/dev/rtc0", O_RDONLY);
    if (fd < 0)
        return 50;

    char iso[32];
    memset(iso, 0, sizeof(iso));
    ssize_t n = read(fd, iso, sizeof(iso) - 1U);
    if (n != 21 || iso[0] != '2' || iso[1] != '0' || iso[19] != 'Z' || iso[20] != '\n') {
        close(fd);
        return 51;
    }

    int rtcTm[9];
    memset(rtcTm, 0, sizeof(rtcTm));
    if (ioctl(fd, _IOR('p', 0x09, int[9]), rtcTm) != 0) {
        close(fd);
        return 52;
    }
    if ((rtcTm[5] + 1900) < 2025 || rtcTm[4] < 0 || rtcTm[4] > 11 || rtcTm[3] < 1 || rtcTm[3] > 31) {
        close(fd);
        return 53;
    }
    close(fd);

    struct timespec rt   = { 0, 0 };
    struct timespec mono = { 0, 0 };
    if (clock_gettime(CLOCK_REALTIME, &rt) != 0 || rt.tv_sec < 1735689600L)
        return 54;
    if (clock_gettime(CLOCK_MONOTONIC, &mono) != 0 || mono.tv_sec < 0 || mono.tv_sec >= 3600)
        return 55;

    struct timespec origRt  = rt;
    struct timespec shifted = { origRt.tv_sec + 120L, 123000000L };
    struct timespec checkRt = { 0, 0 };
    if (clock_settime(CLOCK_REALTIME, &shifted) != 0 || clock_gettime(CLOCK_REALTIME, &checkRt) != 0
        || checkRt.tv_sec < origRt.tv_sec + 115L) {
        return 56;
    }
    if (clock_settime(CLOCK_REALTIME, &origRt) != 0)
        return 57;

    printf("[VICTORIOS] Hardware RTC smoke: OK\n");
    return 0;
}

static int test_pty(void)
{
    int ptm = posix_openpt(O_RDWR | O_NOCTTY);
    if (ptm < 0)
        return 60;

    char slavePath[64] = { 0 };
    if (ptsname_r(ptm, slavePath, sizeof(slavePath)) != 0 || strcmp(slavePath, "/dev/pts/0") != 0) {
        close(ptm);
        return 61;
    }

    // Locked slave open must fail until unlockpt().
    if (open(slavePath, O_RDWR | O_NOCTTY) >= 0) {
        close(ptm);
        return 62;
    }
    if (grantpt(ptm) != 0 || unlockpt(ptm) != 0) {
        close(ptm);
        return 63;
    }

    int pts = open(slavePath, O_RDWR | O_NOCTTY);
    if (pts < 0 || isatty(pts) != 1 || isatty(ptm) != 1) {
        if (pts >= 0)
            close(pts);
        close(ptm);
        return 64;
    }
    char ttyName[64] = { 0 };
    if (ttyname_r(pts, ttyName, sizeof(ttyName)) != 0 || strcmp(ttyName, slavePath) != 0) {
        close(pts);
        close(ptm);
        return 65;
    }

    // Verify TIOCSWINSZ / TIOCGWINSZ propagation between slave and master.
    struct winsize wsSet = { 40, 120, 0, 0 };
    struct winsize wsGot = { 0, 0, 0, 0 };
    if (ioctl(pts, TIOCSWINSZ, &wsSet) != 0 || ioctl(ptm, TIOCGWINSZ, &wsGot) != 0 || wsGot.ws_row != 40
        || wsGot.ws_col != 120) {
        close(pts);
        close(ptm);
        return 66;
    }

    // Canonical ICRNL + echo round-trip.
    if (write(ptm, "hi\r", 3) != 3) {
        close(pts);
        close(ptm);
        return 67;
    }
    char sBuf[16] = { 0 };
    char mBuf[16] = { 0 };
    if (read(pts, sBuf, sizeof(sBuf) - 1U) != 3 || strcmp(sBuf, "hi\n") != 0 || read(ptm, mBuf, sizeof(mBuf) - 1U) != 4
        || strcmp(mBuf, "hi\r\n") != 0) {
        close(pts);
        close(ptm);
        return 68;
    }

    // Raw mode disables line buffering and ICRNL/OPOST.
    struct termios raw = { 0 };
    if (tcgetattr(pts, &raw) != 0) {
        close(pts);
        close(ptm);
        return 69;
    }
    cfmakeraw(&raw);
    if (tcsetattr(pts, TCSAFLUSH, &raw) != 0 || write(ptm, "raw", 3) != 3 || read(pts, sBuf, 3) != 3
        || memcmp(sBuf, "raw", 3) != 0) {
        close(pts);
        close(ptm);
        return 70;
    }

    close(pts);
    close(ptm);

    // forkpty() child inherits slave as 0/1/2 with login_tty and OPOST ONLCR.
    int fm         = -1;
    char fname[64] = { 0 };
    pid_t fpid     = forkpty(&fm, fname, NULL, NULL);
    if (fpid < 0)
        return 71;
    if (fpid == 0) {
        printf("forkpty-ok\n");
        fflush(stdout);
        _exit(0);
    }
    char fOut[64] = { 0 };
    size_t fTotal = 0U;
    for (;;) {
        ssize_t r = read(fm, fOut + fTotal, sizeof(fOut) - 1U - fTotal);
        if (r > 0) {
            fTotal += (size_t)r;
            if (fTotal + 1U >= sizeof(fOut))
                break;
            continue;
        }
        if (r < 0 && (errno == EINTR || errno == EAGAIN))
            continue;
        break;
    }
    close(fm);
    int fStatus = 0;
    if (waitpid(fpid, &fStatus, 0) != fpid || !WIFEXITED(fStatus) || WEXITSTATUS(fStatus) != 0
        || strstr(fOut, "forkpty-ok\r\n") == NULL) {
        return 72;
    }

    printf("[VICTORIOS] PTY smoke: OK\n");
    return 0;
}

static int test_cow_fork(void)
{
    unsigned char* anon = (unsigned char*)mmap(NULL, 8192U, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (anon == MAP_FAILED)
        return 80;
    unsigned char* heapBuf = (unsigned char*)malloc(4096U);
    if (!heapBuf) {
        munmap(anon, 8192U);
        return 81;
    }

    volatile unsigned char stackGuard[4096];
    stackGuard[0]    = 0x11U;
    stackGuard[4095] = 0x22U;
    anon[0]          = 0x33U;
    anon[4096]       = 0x44U;
    heapBuf[0]       = 0x55U;

    pid_t child = fork();
    if (child < 0) {
        free(heapBuf);
        munmap(anon, 8192U);
        return 82;
    }
    if (child == 0) {
        if (stackGuard[0] != 0x11U || stackGuard[4095] != 0x22U || anon[0] != 0x33U || anon[4096] != 0x44U
            || heapBuf[0] != 0x55U) {
            _exit(83);
        }
        stackGuard[0]    = 0xA1U;
        stackGuard[4095] = 0xA2U;
        anon[0]          = 0xA3U;
        anon[4096]       = 0xA4U;
        heapBuf[0]       = 0xA5U;

        pid_t grand = fork();
        if (grand < 0)
            _exit(84);
        if (grand == 0) {
            if (anon[0] != 0xA3U || anon[4096] != 0xA4U)
                _exit(85);
            anon[0] = 0xB3U;
            _exit(0);
        }
        int gStatus = 0;
        if (waitpid(grand, &gStatus, 0) != grand || !WIFEXITED(gStatus) || WEXITSTATUS(gStatus) != 0)
            _exit(86);
        if (anon[0] != 0xA3U || stackGuard[0] != 0xA1U || heapBuf[0] != 0xA5U)
            _exit(87);
        _exit(0);
    }

    int cStatus = 0;
    if (waitpid(child, &cStatus, 0) != child || !WIFEXITED(cStatus) || WEXITSTATUS(cStatus) != 0) {
        free(heapBuf);
        munmap(anon, 8192U);
        return 88;
    }

    // Parent must retain its original pre-fork bytes, and mutating them triggers parent CoW split.
    if (stackGuard[0] != 0x11U || stackGuard[4095] != 0x22U || anon[0] != 0x33U || anon[4096] != 0x44U
        || heapBuf[0] != 0x55U) {
        free(heapBuf);
        munmap(anon, 8192U);
        return 89;
    }
    anon[0]    = 0x77U;
    anon[4096] = 0x88U;
    heapBuf[0] = 0x99U;
    if (anon[0] != 0x77U || anon[4096] != 0x88U || heapBuf[0] != 0x99U) {
        free(heapBuf);
        munmap(anon, 8192U);
        return 90;
    }

    free(heapBuf);
    munmap(anon, 8192U);
    printf("[VICTORIOS] CoW fork smoke: OK\n");
    return 0;
}

static int test_at_and_metadata_root(const char* rootPath, int baseErr)
{
    int dirfd = open(rootPath, O_RDONLY | O_DIRECTORY);
    if (dirfd < 0)
        return baseErr + 1;

    if (mkdirat(dirfd, "at_sub", 0755) != 0) {
        close(dirfd);
        return baseErr + 2;
    }

    int regFd = openat(dirfd, "at_sub/a.txt", O_CREAT | O_RDWR | O_TRUNC, 0644);
    if (regFd < 0) {
        unlinkat(dirfd, "at_sub", AT_REMOVEDIR);
        close(dirfd);
        return baseErr + 3;
    }
    if (write(regFd, "hello", 5) != 5) {
        close(regFd);
        return baseErr + 4;
    }

    struct stat st = { 0 };
    if (fstatat(dirfd, "at_sub/a.txt", &st, 0) != 0 || !S_ISREG(st.st_mode) || st.st_size != 5) {
        close(regFd);
        return baseErr + 5;
    }
    if (fchmodat(dirfd, "at_sub/a.txt", 0600, 0) != 0 || fstatat(dirfd, "at_sub/a.txt", &st, 0) != 0
        || (st.st_mode & 0777) != 0600) {
        close(regFd);
        return baseErr + 6;
    }
    if (faccessat(dirfd, "at_sub/a.txt", R_OK | W_OK, 0) != 0) {
        close(regFd);
        return baseErr + 7;
    }

    if (symlinkat("a.txt", dirfd, "at_sub/sym") != 0) {
        close(regFd);
        return baseErr + 8;
    }
    char lbuf[32] = { 0 };
    if (readlinkat(dirfd, "at_sub/sym", lbuf, sizeof(lbuf)) != 5 || memcmp(lbuf, "a.txt", 5) != 0) {
        close(regFd);
        return baseErr + 9;
    }
    struct stat lst = { 0 };
    if (fstatat(dirfd, "at_sub/sym", &lst, AT_SYMLINK_NOFOLLOW) != 0 || !S_ISLNK(lst.st_mode)) {
        close(regFd);
        return baseErr + 10;
    }

    if (linkat(dirfd, "at_sub/a.txt", dirfd, "at_sub/hard", 0) != 0
        || renameat(dirfd, "at_sub/hard", dirfd, "at_sub/moved") != 0) {
        close(regFd);
        return baseErr + 11;
    }

    errno = 0;
    if (openat(regFd, "x", O_RDONLY) != -1 || errno != ENOTDIR) {
        close(regFd);
        return baseErr + 12;
    }
    int tmpFd = openat(dirfd, "at_sub/moved", O_RDONLY);
    if (tmpFd < 0) {
        close(regFd);
        return baseErr + 13;
    }
    close(tmpFd);
    errno = 0;
    if (openat(tmpFd, "x", O_RDONLY) != -1 || errno != EBADF) {
        close(regFd);
        return baseErr + 14;
    }

    if (fchownat(dirfd, "at_sub/a.txt", 1000, (gid_t)-1, 0) != 0 || fchown(regFd, (uid_t)-1, 1001) != 0
        || fchownat(dirfd, "at_sub/sym", 42, 43, AT_SYMLINK_NOFOLLOW) != 0) {
        close(regFd);
        return baseErr + 15;
    }
    struct stat fst = { 0 };
    if (fstatat(dirfd, "at_sub/a.txt", &st, 0) != 0 || st.st_uid != 1000 || st.st_gid != 1001 || fstat(regFd, &fst) != 0
        || fst.st_uid != 1000 || fst.st_gid != 1001 || fstatat(dirfd, "at_sub/sym", &lst, AT_SYMLINK_NOFOLLOW) != 0
        || lst.st_uid != 42 || lst.st_gid != 43) {
        close(regFd);
        return baseErr + 16;
    }

    struct timespec ts1[2] = { { 1700000100, 0 }, { 1700000200, 0 } };
    if (utimensat(dirfd, "at_sub/a.txt", ts1, 0) != 0 || fstatat(dirfd, "at_sub/a.txt", &st, 0) != 0
        || st.st_atim.tv_sec != 1700000100 || st.st_mtim.tv_sec != 1700000200) {
        close(regFd);
        return baseErr + 17;
    }
    struct timespec ts2[2] = { { 1700000400, 0 }, { 0, UTIME_OMIT } };
    if (futimens(regFd, ts2) != 0 || fstat(regFd, &fst) != 0 || fst.st_atim.tv_sec != 1700000400
        || fst.st_mtim.tv_sec != 1700000200) {
        close(regFd);
        return baseErr + 18;
    }
    if (utimensat(dirfd, "at_sub/a.txt", NULL, 0) != 0 || fstatat(dirfd, "at_sub/a.txt", &st, 0) != 0
        || st.st_mtim.tv_sec < 1700000000) {
        close(regFd);
        return baseErr + 19;
    }

    close(regFd);
    if (unlinkat(dirfd, "at_sub/moved", 0) != 0 || unlinkat(dirfd, "at_sub/sym", 0) != 0
        || unlinkat(dirfd, "at_sub/a.txt", 0) != 0 || unlinkat(dirfd, "at_sub", AT_REMOVEDIR) != 0) {
        close(dirfd);
        return baseErr + 20;
    }
    close(dirfd);
    return 0;
}

static int test_at_and_metadata(void)
{
    int rc = test_at_and_metadata_root("/tmp", 100);
    if (rc != 0)
        return rc;
    rc = test_at_and_metadata_root("/mnt", 130);
    if (rc != 0)
        return rc;
    sync();
    printf("[VICTORIOS] POSIX *at/chown/utimens smoke: OK\n");
    return 0;
}

static int check_static_phdr_cb(struct dl_phdr_info* info, size_t size, void* data)
{
    int* seen = (int*)data;
    if (size >= sizeof(*info) && info->dlpi_phdr != NULL && info->dlpi_phnum > 0U && info->dlpi_name[0] == '\0')
        *seen = 1;
    return 0;
}

/// @brief Verify sleeping `poll()` wakes promptly when a child writes to a pipe. @satisfies VICTORIOS-CORE-005-03
static int test_sleeping_poll(void)
{
    int fds[2] = { -1, -1 };
    if (pipe(fds) != 0)
        return 180;
    pid_t pid = fork();
    if (pid < 0)
        return 181;
    if (pid == 0) {
        const char ch = 'P';
        close(fds[0]);
        usleep(30000U);
        (void)write(fds[1], &ch, 1U);
        close(fds[1]);
        _exit(0);
    }
    struct pollfd pfd = { fds[0], POLLIN, 0 };
    char ch           = 0;
    int status        = 0;
    close(fds[1]);
    ssize_t n = (poll(&pfd, 1U, 2000) == 1 && (pfd.revents & POLLIN) != 0) ? read(fds[0], &ch, 1U) : -1;
    close(fds[0]);
    (void)waitpid(pid, &status, 0);
    return (n == 1 && ch == 'P') ? 0 : 182;
}

/// @brief Verify `16 MB` `shm_open` mapping and `AF_UNIX` `SCM_RIGHTS` transfer. @satisfies VICTORIOS-CORE-005-03
static int test_shm_and_scm_rights(void)
{
    const size_t kSize = 16U * 1024U * 1024U;
    int sv[2]          = { -1, -1 };
    int shm            = shm_open("/cr_smoke", O_CREAT | O_RDWR, 0600);
    if (shm < 0 || ftruncate(shm, (off_t)kSize) != 0)
        return 183;
    unsigned char* p = (unsigned char*)mmap(NULL, kSize, PROT_READ | PROT_WRITE, MAP_SHARED, shm, 0);
    if (p == MAP_FAILED)
        return 184;
    p[0]             = 0x5AU;
    p[kSize - 4096U] = 0xA5U;
    (void)munmap(p, kSize);
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0)
        return 185;
    char sbuf[CMSG_SPACE(sizeof(int))] = { 0 };
    char rbuf[CMSG_SPACE(sizeof(int))] = { 0 };
    char byte = 'S', rbyte = 0;
    struct iovec siov = { &byte, 1U }, riov = { &rbyte, 1U };
    struct msghdr smsg = { .msg_iov = &siov, .msg_iovlen = 1U, .msg_control = sbuf, .msg_controllen = sizeof(sbuf) };
    struct msghdr rmsg = { .msg_iov = &riov, .msg_iovlen = 1U, .msg_control = rbuf, .msg_controllen = sizeof(rbuf) };
    struct cmsghdr* sc = CMSG_FIRSTHDR(&smsg);
    sc->cmsg_level     = SOL_SOCKET;
    sc->cmsg_type      = SCM_RIGHTS;
    sc->cmsg_len       = CMSG_LEN(sizeof(int));
    memcpy(CMSG_DATA(sc), &shm, sizeof(int));
    if (sendmsg(sv[0], &smsg, 0) != 1)
        return 186;
    close(shm);
    if (recvmsg(sv[1], &rmsg, 0) != 1 || rbyte != 'S')
        return 187;
    struct cmsghdr* rc = CMSG_FIRSTHDR(&rmsg);
    int rfd            = -1;
    if (rc && rc->cmsg_type == SCM_RIGHTS)
        memcpy(&rfd, CMSG_DATA(rc), sizeof(int));
    close(sv[0]);
    close(sv[1]);
    unsigned char* q = (rfd >= 0) ? (unsigned char*)mmap(NULL, kSize, PROT_READ, MAP_SHARED, rfd, 0) : MAP_FAILED;
    int ok           = (q != MAP_FAILED && q[0] == 0x5AU && q[kSize - 4096U] == 0xA5U);
    if (q != MAP_FAILED)
        (void)munmap(q, kSize);
    if (rfd >= 0)
        close(rfd);
    (void)shm_unlink("/cr_smoke");
    return ok ? 0 : 189;
}

/// @brief Verify `/dev/input0` non-blocking reads and `/dev/fb0` info or headless `ENODEV`. @satisfies
/// VICTORIOS-CORE-005-03
static int test_fb_and_input(void)
{
    int infd = open("/dev/input0", O_RDONLY | O_NONBLOCK);
    struct input_event ev;
    if (infd < 0)
        return 190;
    ssize_t n = read(infd, &ev, sizeof(ev));
    int e     = errno;
    close(infd);
    if (n < 0 && e != EAGAIN)
        return 191;
    int fbfd = open("/dev/fb0", O_RDWR);
    struct fb_info info;
    if (fbfd < 0)
        return (errno == ENODEV) ? 0 : 192;
    int irc = ioctl(fbfd, FBIOGET_INFO, &info);
    close(fbfd);
    return (irc == 0) ? 0 : 193;
}

/// @brief Verify external `mount_provider` request delegation and `umount2` cleanup. @satisfies VICTORIOS-CORE-005-03
static int test_mount_provider_smoke(void)
{
    void* win   = NULL;
    size_t wlen = 0U;
    int mfd     = mount_provider("/mnt/smoke_ext", 0U, &win, &wlen);
    if (mfd < 0 || win == NULL || wlen != MOUNT_TRANSFER_WINDOW_BYTES)
        return 194;
    struct stat st;
    if (stat("/mnt/smoke_ext/self", &st) != -1 || errno != EDEADLK)
        return 195;
    pid_t pid = fork();
    if (pid < 0)
        return 196;
    if (pid == 0) {
        close(mfd);
        int crc = stat("/mnt/smoke_ext/probe", &st);
        _exit((crc == -1 && errno == ENOSYS) ? 0 : 1);
    }
    struct pollfd pfd = { mfd, POLLIN, 0 };
    struct MountProviderReq req;
    struct MountProviderRep rep = { 0 };
    int served                  = 0;
    if (poll(&pfd, 1U, 2000) == 1 && read(mfd, &req, sizeof(req)) == (ssize_t)sizeof(req)) {
        rep.req_id = req.req_id;
        rep.status = -ENOSYS;
        served     = (write(mfd, &rep, sizeof(rep)) == (ssize_t)sizeof(rep));
    }
    int status = 0;
    (void)waitpid(pid, &status, 0);
    int urc = umount2("/mnt/smoke_ext", 0);
    (void)munmap(win, wlen);
    close(mfd);
    return (served && urc == 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0) ? 0 : 197;
}

int main(void)
{
    int staticPhdrSeen = 0;
    if (dl_iterate_phdr(check_static_phdr_cb, &staticPhdrSeen) != 0 || !staticPhdrSeen) {
        return 170;
    }

    char* heap = (char*)malloc(128U);
    if (!heap) {
        return 1;
    }
    strcpy(heap, "heap-ok");

    FILE* motd = fopen("/etc/motd", "r");
    char line[64];
    if (!motd || !fgets(line, sizeof(line), motd)) {
        free(heap);
        return 2;
    }
    fclose(motd);

    pid_t pid = fork();
    if (pid < 0) {
        free(heap);
        return 3;
    }
    if (pid == 0) {
        _exit(21);
    }

    int status = 0;
    if (waitpid(pid, &status, 0) != pid || !WIFEXITED(status) || WEXITSTATUS(status) != 21) {
        free(heap);
        return 4;
    }

    int rc = test_sockets();
    rc     = (rc == 0) ? test_ext2_storage() : rc;
    rc     = (rc == 0) ? test_hardware_rtc() : rc;
    rc     = (rc == 0) ? test_pty() : rc;
    rc     = (rc == 0) ? test_cow_fork() : rc;
    rc     = (rc == 0) ? test_at_and_metadata() : rc;
    rc     = (rc == 0) ? test_sleeping_poll() : rc;
    rc     = (rc == 0) ? test_shm_and_scm_rights() : rc;
    rc     = (rc == 0) ? test_fb_and_input() : rc;
    rc     = (rc == 0) ? test_mount_provider_smoke() : rc;
    if (rc != 0) {
        printf("[VICTORIOS] libc smoke FAIL rc=%d errno=%d\n", rc, errno);
        fflush(stdout);
        free(heap);
        return rc;
    }

    printf("[VICTORIOS] libc smoke: OK (%s)\n", heap);
    fflush(stdout);
    free(heap);
    return 0;
}
