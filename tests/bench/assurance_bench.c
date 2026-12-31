/// @file assurance_bench.c
/// @brief Optional Ring-3 microbenchmarks for software EDAC and redundancy presets.

#include "bench_common.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

/// @brief Microkernel syscall number for `EdacInfo`.
static const uint64_t kSysEdacInfo = 61ULL;

/// @brief Microkernel syscall number for `RedundancyInfo`.
static const uint64_t kSysRedundancyInfo = 62ULL;

/// @brief C mirror of `victorios::abi::EdacTelemetry` (80 bytes).
typedef struct {
    /// @brief Total corrected errors observed since boot.
    uint64_t totalCe;
    /// @brief Total uncorrectable errors detected since boot.
    uint64_t totalUe;
    /// @brief Total physical frame migrations triggered by error thresholds.
    uint64_t migratedFrames;
    /// @brief Total physical 4 kB frames permanently quarantined.
    uint64_t quarantinedFrames;
    /// @brief Total page checks completed by the background scrubber.
    uint64_t scrubbedPages;
    /// @brief Total active user pages tracked by the EDAC tracker.
    uint64_t trackedPages;
    /// @brief Total free frames screened during boot DRAM pattern tests.
    uint64_t bootScreenedFrames;
    /// @brief Total frames failing boot DRAM pattern screening.
    uint64_t bootBadFrames;
    /// @brief Total `strict_trap` single-step re-seal events completed.
    uint64_t strictTrapSteps;
    /// @brief Encoded build flags and per-domain profile bitfield.
    uint64_t activeFlags;
} BenchEdacTelemetry;

_Static_assert(sizeof(BenchEdacTelemetry) == 80U, "BenchEdacTelemetry must be 80 bytes");

/// @brief C mirror of `victorios::abi::RedundancyTelemetry` (80 bytes).
typedef struct {
    /// @brief Total configured redundancy groups.
    uint64_t groupCount;
    /// @brief Total active primary or voting replicas attached.
    uint64_t activeReplicas;
    /// @brief Total hot-standby shadow replicas armed with closed gates.
    uint64_t standbyReplicas;
    /// @brief Total voting rounds committed after quorum.
    uint64_t votedCommits;
    /// @brief Total voting rounds failing to reach quorum.
    uint64_t quorumFailures;
    /// @brief Total replica payload divergences detected.
    uint64_t divergences;
    /// @brief Total standby promotions triggered by replica faults.
    uint64_t failovers;
    /// @brief Total cutovers initiated by uncorrectable EDAC errors.
    uint64_t edacUeCutovers;
    /// @brief Total transitions into Simplex fallback mode.
    uint64_t simplexFallbacks;
    /// @brief Encoded build flags and per-group mode bitfield.
    uint64_t activeFlags;
} BenchRedundancyTelemetry;

_Static_assert(sizeof(BenchRedundancyTelemetry) == 80U, "BenchRedundancyTelemetry must be 80 bytes");

/// @brief Read one file into a caller stack buffer and verify a positive byte count.
/// @param path Target procfs file path.
/// @param buf Destination buffer.
/// @param cap Byte capacity of `buf`.
/// @return Zero on success, or `-1` on error.
static int readProcFileOnce(const char* path, char* buf, size_t cap)
{
    const int fd = open(path, O_RDONLY);
    if (fd < 0) {
        return -1;
    }
    const ssize_t n = read(fd, buf, cap);
    close(fd);
    if (n <= 0) {
        return -1;
    }
    g_sink += (uint64_t)(unsigned char)buf[0];
    return 0;
}

/// @brief Measure `SyscallNumber::EdacInfo` latency across 2000 calls.
static void benchEdacInfoSyscall(void)
{
    const uint64_t iters = 2000ULL;
    BenchEdacTelemetry info;
    memset(&info, 0, sizeof(info));
    int rc = 0;
    benchStart("edac_info_syscall");

    for (uint64_t i = 0ULL; i < 16ULL; ++i) {
        if (rawSyscall3(kSysEdacInfo, (uint64_t)(uintptr_t)&info, 0ULL, 0ULL) != 0LL) {
            rc = -1;
            break;
        }
    }

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters && rc == 0; ++i) {
        if (rawSyscall3(kSysEdacInfo, (uint64_t)(uintptr_t)&info, 0ULL, 0ULL) != 0LL) {
            rc = -1;
            break;
        }
        g_sink += info.scrubbedPages + info.trackedPages;
    }
    const uint64_t t1 = readTscEnd();

    benchReport("edac_info_syscall", iters, t1 - t0, 0ULL, rc);
}

/// @brief Measure `SyscallNumber::RedundancyInfo` latency across 2000 calls.
static void benchRedundancyInfoSyscall(void)
{
    const uint64_t iters = 2000ULL;
    BenchRedundancyTelemetry info;
    memset(&info, 0, sizeof(info));
    int rc = 0;
    benchStart("redundancy_info_syscall");

    for (uint64_t i = 0ULL; i < 16ULL; ++i) {
        if (rawSyscall3(kSysRedundancyInfo, (uint64_t)(uintptr_t)&info, 0ULL, 0ULL) != 0LL) {
            rc = -1;
            break;
        }
    }

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters && rc == 0; ++i) {
        if (rawSyscall3(kSysRedundancyInfo, (uint64_t)(uintptr_t)&info, 0ULL, 0ULL) != 0LL) {
            rc = -1;
            break;
        }
        g_sink += info.votedCommits + info.activeReplicas;
    }
    const uint64_t t1 = readTscEnd();

    benchReport("redundancy_info_syscall", iters, t1 - t0, 0ULL, rc);
}

/// @brief Measure combined `/proc/edac` and `/proc/redundancy` open, read, and close latency.
static void benchProcEdacRedundancyRead(void)
{
    const uint64_t iters = 100ULL;
    char buf[1024];
    int rc = 0;
    benchStart("proc_edac_redundancy_read");

    for (uint64_t i = 0ULL; i < 4ULL; ++i) {
        if (readProcFileOnce("/proc/edac", buf, sizeof(buf)) != 0
            || readProcFileOnce("/proc/redundancy", buf, sizeof(buf)) != 0) {
            rc = -1;
            break;
        }
    }

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters && rc == 0; ++i) {
        if (readProcFileOnce("/proc/edac", buf, sizeof(buf)) != 0
            || readProcFileOnce("/proc/redundancy", buf, sizeof(buf)) != 0) {
            rc = -1;
            break;
        }
    }
    const uint64_t t1 = readTscEnd();

    benchReport("proc_edac_redundancy_read", iters, t1 - t0, 0ULL, rc);
}

/// @brief Measure small 64-byte `pwrite` and `pread` round-trips against `/tmp`.
static void benchVfsTmrSmallRw64b(void)
{
    const uint64_t iters = 200ULL;
    const size_t chunk   = 64U;
    const char* path     = "/tmp/bench_tmr_small";
    int rc               = 0;
    benchStart("vfs_tmr_small_rw_64b");

    const int fd = open(path, O_CREAT | O_TRUNC | O_RDWR, 0644);
    if (fd < 0) {
        benchReport("vfs_tmr_small_rw_64b", iters, 0ULL, (uint64_t)chunk, -1);
        return;
    }

    for (uint64_t i = 0ULL; i < 4ULL; ++i) {
        if (pwrite(fd, g_ioBuf, chunk, 0) != (ssize_t)chunk
            || pread(fd, g_ioRxBuf, chunk, 0) != (ssize_t)chunk) {
            rc = -1;
            break;
        }
    }

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters && rc == 0; ++i) {
        if (pwrite(fd, g_ioBuf, chunk, 0) != (ssize_t)chunk
            || pread(fd, g_ioRxBuf, chunk, 0) != (ssize_t)chunk) {
            rc = -1;
            break;
        }
        g_sink += g_ioRxBuf[0];
    }
    const uint64_t t1 = readTscEnd();

    close(fd);
    unlink(path);
    benchReport("vfs_tmr_small_rw_64b", iters, t1 - t0, (uint64_t)chunk, rc);
}

/// @brief Measure 1024-byte `AF_INET` `SOCK_DGRAM` loopback round-trips via `net.elf`.
static void benchNetVotedUdp1k(void)
{
    const uint64_t iters  = 200ULL;
    const size_t msgBytes = 1024U;
    benchStart("net_voted_udp_1k");

    const int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        benchReport("net_voted_udp_1k", iters, 0ULL, (uint64_t)msgBytes, -1);
        return;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_port        = 0U;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t addrLen    = (socklen_t)sizeof(addr);
    if (bind(fd, (const struct sockaddr*)&addr, addrLen) != 0
        || getsockname(fd, (struct sockaddr*)&addr, &addrLen) != 0) {
        close(fd);
        benchReport("net_voted_udp_1k", iters, 0ULL, (uint64_t)msgBytes, -1);
        return;
    }

    int rc = 0;
    for (uint64_t i = 0ULL; i < 8ULL; ++i) {
        if (sendto(fd, g_ioBuf, msgBytes, 0, (const struct sockaddr*)&addr, addrLen) != (ssize_t)msgBytes
            || recvfrom(fd, g_ioRxBuf, msgBytes, 0, NULL, NULL) != (ssize_t)msgBytes) {
            rc = -1;
            break;
        }
    }

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters && rc == 0; ++i) {
        g_ioBuf[0] = (uint8_t)i;
        if (sendto(fd, g_ioBuf, msgBytes, 0, (const struct sockaddr*)&addr, addrLen) != (ssize_t)msgBytes
            || recvfrom(fd, g_ioRxBuf, msgBytes, 0, NULL, NULL) != (ssize_t)msgBytes) {
            rc = -1;
            break;
        }
        g_sink += g_ioRxBuf[0];
    }
    const uint64_t t1 = readTscEnd();

    close(fd);
    benchReport("net_voted_udp_1k", iters, t1 - t0, (uint64_t)msgBytes, rc);
}

/// @brief Measure repeated `open`, `fstat`, and `close` churn through `posix.elf`.
static void benchPosixVotedFdChurn(void)
{
    const uint64_t iters = 200ULL;
    const char* path     = "/tmp/bench_fd_churn";
    int rc               = 0;
    benchStart("posix_voted_fd_churn");

    const int initFd = open(path, O_CREAT | O_TRUNC | O_RDWR, 0644);
    if (initFd < 0) {
        benchReport("posix_voted_fd_churn", iters, 0ULL, 0ULL, -1);
        return;
    }
    close(initFd);

    struct stat st;
    for (uint64_t i = 0ULL; i < 4ULL; ++i) {
        const int fd = open(path, O_RDWR);
        if (fd < 0 || fstat(fd, &st) != 0) {
            if (fd >= 0) {
                close(fd);
            }
            rc = -1;
            break;
        }
        close(fd);
    }

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters && rc == 0; ++i) {
        const int fd = open(path, O_RDWR);
        if (fd < 0 || fstat(fd, &st) != 0) {
            if (fd >= 0) {
                close(fd);
            }
            rc = -1;
            break;
        }
        g_sink += (uint64_t)st.st_size + (uint64_t)fd;
        close(fd);
    }
    const uint64_t t1 = readTscEnd();

    unlink(path);
    benchReport("posix_voted_fd_churn", iters, t1 - t0, 0ULL, rc);
}

/// @brief Print one structured EDAC and redundancy telemetry snapshot line.
static void emitAssuranceTelemetry(void)
{
    BenchEdacTelemetry edac;
    BenchRedundancyTelemetry red;
    memset(&edac, 0, sizeof(edac));
    memset(&red, 0, sizeof(red));
    const int64_t edacRc = rawSyscall3(kSysEdacInfo, (uint64_t)(uintptr_t)&edac, 0ULL, 0ULL);
    const int64_t redRc  = rawSyscall3(kSysRedundancyInfo, (uint64_t)(uintptr_t)&red, 0ULL, 0ULL);
    if (edacRc != 0LL || redRc != 0LL) {
        return;
    }
    printf("[BENCH] TELEMETRY tracked_pages=%llu scrubbed_pages=%llu total_ce=%llu total_ue=%llu "
           "edac_flags=0x%llx group_count=%llu active_replicas=%llu standby_replicas=%llu "
           "voted_commits=%llu divergences=%llu failovers=%llu edac_ue_cutovers=%llu "
           "redundancy_flags=0x%llx\n",
        (unsigned long long)edac.trackedPages, (unsigned long long)edac.scrubbedPages,
        (unsigned long long)edac.totalCe, (unsigned long long)edac.totalUe,
        (unsigned long long)edac.activeFlags, (unsigned long long)red.groupCount,
        (unsigned long long)red.activeReplicas, (unsigned long long)red.standbyReplicas,
        (unsigned long long)red.votedCommits, (unsigned long long)red.divergences,
        (unsigned long long)red.failovers, (unsigned long long)red.edacUeCutovers,
        (unsigned long long)red.activeFlags);
    fflush(stdout);
}

/// @brief Execute the optional assurance microbenchmarks and emit live telemetry.
void runAssuranceBenchmarks(void)
{
    benchEdacInfoSyscall();
    benchRedundancyInfoSyscall();
    benchProcEdacRedundancyRead();
    benchVfsTmrSmallRw64b();
    benchNetVotedUdp1k();
    benchPosixVotedFdChurn();
    emitAssuranceTelemetry();
}
