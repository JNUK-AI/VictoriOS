/// @file core_os_bench.c
/// @brief Standalone Ring-3 microbenchmark suite for VictoriOS Core OS hot paths.

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <sched.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

/// @brief Microkernel syscall number for `Yield`.
static const uint64_t kSysYield = 2ULL;

/// @brief Microkernel syscall number for `GetTid`.
static const uint64_t kSysGetTid = 3ULL;

/// @brief Microkernel syscall number for `GetTicks`.
static const uint64_t kSysGetTicks = 19ULL;

/// @brief Global volatile sink preventing dead-code elimination of benchmark values.
static volatile uint64_t g_sink = 0ULL;

/// @brief Total passed benchmark count.
static int g_passed = 0;

/// @brief Total failed benchmark count.
static int g_failed = 0;

/// @brief Static 64 KiB source buffer for memory copy benchmarks.
static uint8_t g_copySrc[65536];

/// @brief Static 64 KiB destination buffer for memory copy and memset benchmarks.
static uint8_t g_copyDst[65536];

/// @brief Static 4 KiB buffer for file and pipe I/O benchmarks.
static uint8_t g_ioBuf[4096];

/// @brief Static 4 KiB receive buffer for file and pipe I/O benchmarks.
static uint8_t g_ioRxBuf[4096];

/// @brief Read serialized `RDTSC` timestamp before a benchmark window.
/// @return 64-bit hardware timestamp counter value.
static inline uint64_t readTscStart(void)
{
    uint32_t lo = 0U;
    uint32_t hi = 0U;
    asm volatile("lfence\n\trdtsc" : "=a"(lo), "=d"(hi) : : "memory");
    return ((uint64_t)hi << 32) | (uint64_t)lo;
}

/// @brief Read serialized `RDTSC` timestamp after a benchmark window.
/// @return 64-bit hardware timestamp counter value.
static inline uint64_t readTscEnd(void)
{
    uint32_t lo = 0U;
    uint32_t hi = 0U;
    asm volatile("lfence\n\trdtsc" : "=a"(lo), "=d"(hi) : : "memory");
    return ((uint64_t)hi << 32) | (uint64_t)lo;
}

/// @brief Invoke a 3-argument Ring-0 system call using System V AMD64 ABI registers.
/// @param number Syscall number passed in `RAX`.
/// @param arg0 First argument passed in `RDI`.
/// @param arg1 Second argument passed in `RSI`.
/// @param arg2 Third argument passed in `RDX`.
/// @return Signed 64-bit kernel return code.
static inline int64_t rawSyscall3(uint64_t number, uint64_t arg0, uint64_t arg1, uint64_t arg2)
{
    int64_t result  = (int64_t)number;
    uint64_t rdiVal = arg0;
    uint64_t rsiVal = arg1;
    uint64_t rdxVal = arg2;
    asm volatile("syscall"
        : "+a"(result), "+D"(rdiVal), "+S"(rsiVal), "+d"(rdxVal)
        :
        : "rcx", "r8", "r9", "r10", "r11", "memory");
    return result;
}

/// @brief Emit the start marker for one benchmark.
/// @param name Benchmark identifier string.
static void benchStart(const char* name)
{
    printf("[BENCH] START %s\n", name);
    fflush(stdout);
}

/// @brief Emit the result line for one benchmark and update pass/fail totals.
/// @param name Benchmark identifier string.
/// @param iters Number of timed iterations executed.
/// @param totalCycles Elapsed `RDTSC` cycles across all timed iterations.
/// @param bytesPerOp Bytes processed per iteration, or 0 for latency tests.
/// @param rc Zero on success, non-zero on failure.
static void benchReport(const char* name, uint64_t iters, uint64_t totalCycles, uint64_t bytesPerOp, int rc)
{
    const uint64_t perOp = iters > 0ULL ? (totalCycles / iters) : 0ULL;
    printf("[BENCH] RESULT %s iters=%llu total_cycles=%llu cycles_per_op=%llu bytes_per_op=%llu rc=%d\n", name,
        (unsigned long long)iters, (unsigned long long)totalCycles, (unsigned long long)perOp,
        (unsigned long long)bytesPerOp, rc);
    fflush(stdout);
    if (rc == 0)
        ++g_passed;
    else
        ++g_failed;
}

/// @brief Write exactly `len` bytes to `fd`, retrying on partial writes or `EINTR`.
/// @param fd Target open file descriptor.
/// @param buf Source byte buffer.
/// @param len Exact byte count to write.
/// @return Zero on success, or `-1` on error.
static int writeAll(int fd, const void* buf, size_t len)
{
    const uint8_t* ptr = (const uint8_t*)buf;
    size_t done        = 0U;
    while (done < len) {
        const ssize_t n = write(fd, ptr + done, len - done);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (n == 0)
            return -1;
        done += (size_t)n;
    }
    return 0;
}

/// @brief Read exactly `len` bytes from `fd`, retrying on partial reads or `EINTR`.
/// @param fd Source open file descriptor.
/// @param buf Destination byte buffer.
/// @param len Exact byte count to read.
/// @return Zero on success, or `-1` on EOF or error.
static int readAll(int fd, void* buf, size_t len)
{
    uint8_t* ptr = (uint8_t*)buf;
    size_t done  = 0U;
    while (done < len) {
        const ssize_t n = read(fd, ptr + done, len - done);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (n == 0)
            return -1;
        done += (size_t)n;
    }
    return 0;
}

/// @brief Measure a pure register arithmetic loop as a CPU calibration anchor.
static void benchCalibAluLoop(void)
{
    const uint64_t iters = 20000ULL;
    uint64_t state       = 0x9E3779B97F4A7C15ULL;
    benchStart("calib_alu_loop");

    for (uint64_t i = 0ULL; i < 64ULL; ++i) {
        state ^= state << 13U;
        state ^= state >> 7U;
        state ^= state << 17U;
        state = state * 0x2545F4914F6CDD1DULL + 1ULL;
    }

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters; ++i) {
        for (uint32_t s = 0U; s < 64U; ++s) {
            state ^= state << 13U;
            state ^= state >> 7U;
            state ^= state << 17U;
            state = state * 0x2545F4914F6CDD1DULL + 1ULL;
        }
    }
    const uint64_t t1 = readTscEnd();

    g_sink += state;
    benchReport("calib_alu_loop", iters, t1 - t0, 0ULL, state != 0ULL ? 0 : 1);
}

/// @brief Measure a fixed 64 kB sequential read sweep as a memory calibration anchor.
static void benchCalibMemSweep64k(void)
{
    const uint64_t iters = 2000ULL;
    const uint64_t words = (uint64_t)(sizeof(g_copySrc) / sizeof(uint64_t));
    const uint64_t* ptr  = (const uint64_t*)(const void*)g_copySrc;
    uint64_t acc         = 0ULL;
    benchStart("calib_mem_sweep_64k");

    for (uint64_t i = 0ULL; i < 8ULL; ++i) {
        for (uint64_t w = 0ULL; w < words; ++w)
            acc += ptr[w];
    }

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters; ++i) {
        for (uint64_t w = 0ULL; w < words; ++w)
            acc += ptr[w];
    }
    const uint64_t t1 = readTscEnd();

    g_sink += acc;
    benchReport("calib_mem_sweep_64k", iters, t1 - t0, (uint64_t)sizeof(g_copySrc), acc != 0ULL ? 0 : 1);
}

/// @brief Measure direct `GetTid` Ring-0 syscall latency.
static void benchSyscallGettid(void)
{
    const uint64_t iters = 20000ULL;
    benchStart("syscall_gettid");
    int64_t acc = 0;
    for (uint64_t i = 0ULL; i < 64ULL; ++i)
        acc += rawSyscall3(kSysGetTid, 0ULL, 0ULL, 0ULL);

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters; ++i)
        acc += rawSyscall3(kSysGetTid, 0ULL, 0ULL, 0ULL);
    const uint64_t t1 = readTscEnd();

    g_sink += (uint64_t)acc;
    benchReport("syscall_gettid", iters, t1 - t0, 0ULL, acc > 0 ? 0 : 1);
}

/// @brief Measure direct `GetTicks` Ring-0 syscall latency.
static void benchSyscallGetticks(void)
{
    const uint64_t iters = 20000ULL;
    benchStart("syscall_getticks");
    int64_t acc = 0;
    for (uint64_t i = 0ULL; i < 64ULL; ++i)
        acc += rawSyscall3(kSysGetTicks, 0ULL, 0ULL, 0ULL);

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters; ++i)
        acc += rawSyscall3(kSysGetTicks, 0ULL, 0ULL, 0ULL);
    const uint64_t t1 = readTscEnd();

    g_sink += (uint64_t)acc;
    benchReport("syscall_getticks", iters, t1 - t0, 0ULL, 0);
}

/// @brief Measure zero-syscall `vDSO` `clock_gettime(CLOCK_MONOTONIC)` latency.
static void benchVdsoClockGettime(void)
{
    const uint64_t iters = 20000ULL;
    struct timespec ts;
    int rc = 0;
    benchStart("vdso_clock_gettime");
    for (uint64_t i = 0ULL; i < 64ULL; ++i) {
        if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
            rc = -1;
    }

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters; ++i) {
        if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
            rc = -1;
            break;
        }
        g_sink += (uint64_t)ts.tv_nsec;
    }
    const uint64_t t1 = readTscEnd();

    benchReport("vdso_clock_gettime", iters, t1 - t0, 0ULL, rc);
}

/// @brief Measure direct `Yield` syscall scheduling round-trip latency.
static void benchSchedYield(void)
{
    const uint64_t iters = 5000ULL;
    benchStart("sched_yield");
    int64_t acc = 0;
    for (uint64_t i = 0ULL; i < 32ULL; ++i)
        acc += rawSyscall3(kSysYield, 0ULL, 0ULL, 0ULL);

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters; ++i)
        acc += rawSyscall3(kSysYield, 0ULL, 0ULL, 0ULL);
    const uint64_t t1 = readTscEnd();

    g_sink += (uint64_t)acc;
    benchReport("sched_yield", iters, t1 - t0, 0ULL, 0);
}

/// @brief Measure synchronous `IpcCall` latency via `getuid()` to `posix.elf`.
static void benchIpcPosixGetuid(void)
{
    const uint64_t iters = 2000ULL;
    benchStart("ipc_posix_getuid");
    uint64_t acc = 0ULL;
    for (uint64_t i = 0ULL; i < 16ULL; ++i)
        acc += (uint64_t)getuid();

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters; ++i)
        acc += (uint64_t)getuid();
    const uint64_t t1 = readTscEnd();

    g_sink += acc;
    benchReport("ipc_posix_getuid", iters, t1 - t0, 0ULL, 0);
}

/// @brief Measure aggregate parallel throughput of `4` processes calling `getuid()` concurrently.
static void benchIpcParallel4ProcGetuid(void)
{
    const uint64_t procs        = 4ULL;
    const uint64_t itersPerProc = 1000ULL;
    int startPipe[2]            = { -1, -1 };
    int readyPipe[2]            = { -1, -1 };
    benchStart("ipc_parallel_4proc_getuid");
    if (pipe(startPipe) != 0 || pipe(readyPipe) != 0) {
        if (startPipe[0] >= 0) {
            close(startPipe[0]);
            close(startPipe[1]);
        }
        benchReport("ipc_parallel_4proc_getuid", procs * itersPerProc, 0ULL, 0ULL, -1);
        return;
    }

    pid_t pids[4] = { -1, -1, -1, -1 };
    int rc        = 0;
    for (uint64_t p = 0ULL; p < procs; ++p) {
        const pid_t pid = fork();
        if (pid < 0) {
            rc = -1;
            break;
        }
        if (pid == 0) {
            close(readyPipe[0]);
            close(startPipe[1]);
            char tok = 'R';
            (void)write(readyPipe[1], &tok, 1U);
            close(readyPipe[1]);
            (void)read(startPipe[0], &tok, 1U);
            close(startPipe[0]);
            uint64_t acc = 0ULL;
            for (uint64_t i = 0ULL; i < itersPerProc; ++i)
                acc += (uint64_t)getuid();
            _exit(acc == 0ULL ? 0 : 0);
        }
        pids[p] = pid;
    }

    close(readyPipe[1]);
    close(startPipe[0]);
    for (uint64_t p = 0ULL; p < procs && rc == 0; ++p) {
        char tok = 0;
        if (read(readyPipe[0], &tok, 1U) != 1)
            rc = -1;
    }
    close(readyPipe[0]);

    const uint64_t t0 = readTscStart();
    if (rc == 0) {
        const char go[4] = { 'G', 'G', 'G', 'G' };
        (void)write(startPipe[1], go, 4U);
    }
    close(startPipe[1]);

    for (uint64_t p = 0ULL; p < procs; ++p) {
        if (pids[p] > 0) {
            int st = 0;
            if (waitpid(pids[p], &st, 0) != pids[p] || !WIFEXITED(st) || WEXITSTATUS(st) != 0)
                rc = -1;
        }
    }
    const uint64_t t1 = readTscEnd();

    benchReport("ipc_parallel_4proc_getuid", procs * itersPerProc, t1 - t0, 0ULL, rc);
}

/// @brief Measure multi-server `posix.elf` to `vfs.elf` IPC round-trip via `stat("/etc/motd")`.
static void benchIpcVfsStat(void)
{
    const uint64_t iters = 500ULL;
    struct stat st;
    int rc = 0;
    benchStart("ipc_vfs_stat");

    for (uint64_t i = 0ULL; i < 8ULL; ++i) {
        if (stat("/etc/motd", &st) != 0)
            rc = -1;
    }

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters; ++i) {
        if (stat("/etc/motd", &st) != 0) {
            rc = -1;
            break;
        }
        g_sink += (uint64_t)st.st_size;
    }
    const uint64_t t1 = readTscEnd();

    benchReport("ipc_vfs_stat", iters, t1 - t0, 0ULL, rc);
}

/// @brief Measure aggregate parallel throughput of `4` processes calling `stat("/etc/motd")`.
static void benchIpcParallel4ProcVfsStat(void)
{
    const uint64_t procs        = 4ULL;
    const uint64_t itersPerProc = 500ULL;
    int startPipe[2]            = { -1, -1 };
    int readyPipe[2]            = { -1, -1 };
    benchStart("ipc_parallel_4proc_vfs_stat");
    if (pipe(startPipe) != 0 || pipe(readyPipe) != 0) {
        if (startPipe[0] >= 0) {
            close(startPipe[0]);
            close(startPipe[1]);
        }
        benchReport("ipc_parallel_4proc_vfs_stat", procs * itersPerProc, 0ULL, 0ULL, -1);
        return;
    }

    pid_t pids[4] = { -1, -1, -1, -1 };
    int rc        = 0;
    for (uint64_t p = 0ULL; p < procs; ++p) {
        const pid_t pid = fork();
        if (pid < 0) {
            rc = -1;
            break;
        }
        if (pid == 0) {
            close(readyPipe[0]);
            close(startPipe[1]);
            char tok = 'R';
            (void)write(readyPipe[1], &tok, 1U);
            close(readyPipe[1]);
            (void)read(startPipe[0], &tok, 1U);
            close(startPipe[0]);
            struct stat st;
            uint64_t acc = 0ULL;
            int childRc  = 0;
            for (uint64_t i = 0ULL; i < itersPerProc; ++i) {
                if (stat("/etc/motd", &st) != 0) {
                    childRc = 1;
                    break;
                }
                acc += (uint64_t)st.st_size;
            }
            _exit(childRc == 0 && acc > 0ULL ? 0 : 1);
        }
        pids[p] = pid;
    }

    close(readyPipe[1]);
    close(startPipe[0]);
    for (uint64_t p = 0ULL; p < procs && rc == 0; ++p) {
        char tok = 0;
        if (read(readyPipe[0], &tok, 1U) != 1)
            rc = -1;
    }
    close(readyPipe[0]);

    const uint64_t t0 = readTscStart();
    if (rc == 0) {
        const char go[4] = { 'G', 'G', 'G', 'G' };
        (void)write(startPipe[1], go, 4U);
    }
    close(startPipe[1]);

    for (uint64_t p = 0ULL; p < procs; ++p) {
        if (pids[p] > 0) {
            int st = 0;
            if (waitpid(pids[p], &st, 0) != pids[p] || !WIFEXITED(st) || WEXITSTATUS(st) != 0)
                rc = -1;
        }
    }
    const uint64_t t1 = readTscEnd();

    benchReport("ipc_parallel_4proc_vfs_stat", procs * itersPerProc, t1 - t0, 0ULL, rc);
}

/// @brief Measure uncontended `pthread_mutex_lock` + `pthread_mutex_unlock` latency.
static void benchPthreadMutexUncontended(void)
{
    const uint64_t iters = 10000ULL;
    pthread_mutex_t mtx  = PTHREAD_MUTEX_INITIALIZER;
    int rc               = 0;
    benchStart("pthread_mutex_uncontended");

    for (uint64_t i = 0ULL; i < 64ULL; ++i) {
        pthread_mutex_lock(&mtx);
        g_sink += i;
        pthread_mutex_unlock(&mtx);
    }

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters; ++i) {
        if (pthread_mutex_lock(&mtx) != 0) {
            rc = -1;
            break;
        }
        g_sink += 1ULL;
        if (pthread_mutex_unlock(&mtx) != 0) {
            rc = -1;
            break;
        }
    }
    const uint64_t t1 = readTscEnd();

    pthread_mutex_destroy(&mtx);
    benchReport("pthread_mutex_uncontended", iters, t1 - t0, 0ULL, rc);
}

/// @brief Shared state for `pthread_cond_pingpong`.
struct CondPingPongState {
    /// @brief Mutex protecting `turn` and `done`.
    pthread_mutex_t mtx;
    /// @brief Condition variable signaled on turn handoff.
    pthread_cond_t cond;
    /// @brief Active turn owner (`0` = main, `1` = worker).
    int turn;
    /// @brief Total timed round-trips plus warmup.
    uint64_t totalRounds;
    /// @brief Failure flag reported by worker thread.
    int err;
};

/// @brief Worker thread echoing condition-variable turns back to main thread.
/// @param arg Pointer to `CondPingPongState`.
/// @return Always `NULL`.
static void* condPingPongWorker(void* arg)
{
    struct CondPingPongState* st = (struct CondPingPongState*)arg;
    for (uint64_t i = 0ULL; i < st->totalRounds; ++i) {
        if (pthread_mutex_lock(&st->mtx) != 0) {
            st->err = -1;
            return NULL;
        }
        while (st->turn != 1)
            pthread_cond_wait(&st->cond, &st->mtx);
        st->turn = 0;
        pthread_cond_signal(&st->cond);
        pthread_mutex_unlock(&st->mtx);
    }
    return NULL;
}

/// @brief Measure 2-thread condition-variable / futex ping-pong round-trip latency.
static void benchPthreadCondPingpong(void)
{
    const uint64_t warmup = 8ULL;
    const uint64_t iters  = 200ULL;
    struct CondPingPongState st;
    pthread_mutex_init(&st.mtx, NULL);
    pthread_cond_init(&st.cond, NULL);
    st.turn        = 0;
    st.totalRounds = warmup + iters;
    st.err         = 0;

    pthread_t worker;
    benchStart("pthread_cond_pingpong");
    if (pthread_create(&worker, NULL, condPingPongWorker, &st) != 0) {
        pthread_cond_destroy(&st.cond);
        pthread_mutex_destroy(&st.mtx);
        benchReport("pthread_cond_pingpong", iters, 0ULL, 0ULL, -1);
        return;
    }

    for (uint64_t i = 0ULL; i < warmup; ++i) {
        pthread_mutex_lock(&st.mtx);
        st.turn = 1;
        pthread_cond_signal(&st.cond);
        while (st.turn != 0)
            pthread_cond_wait(&st.cond, &st.mtx);
        pthread_mutex_unlock(&st.mtx);
    }

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters; ++i) {
        pthread_mutex_lock(&st.mtx);
        st.turn = 1;
        pthread_cond_signal(&st.cond);
        while (st.turn != 0)
            pthread_cond_wait(&st.cond, &st.mtx);
        pthread_mutex_unlock(&st.mtx);
    }
    const uint64_t t1 = readTscEnd();

    pthread_join(worker, NULL);
    pthread_cond_destroy(&st.cond);
    pthread_mutex_destroy(&st.mtx);
    benchReport("pthread_cond_pingpong", iters, t1 - t0, 0ULL, st.err);
}

/// @brief Minimal worker thread for `pthread_create_join`.
/// @param arg Unused argument pointer.
/// @return Constant sentinel pointer.
static void* noopWorker(void* arg)
{
    g_sink += (uint64_t)(uintptr_t)arg;
    return arg;
}

/// @brief Measure sequential `pthread_create` + `pthread_join` latency.
static void benchPthreadCreateJoin(void)
{
    const uint64_t iters = 30ULL;
    int rc               = 0;
    benchStart("pthread_create_join");

    pthread_t th;
    void* ret = NULL;
    if (pthread_create(&th, NULL, noopWorker, (void*)1) != 0 || pthread_join(th, &ret) != 0)
        rc = -1;

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters && rc == 0; ++i) {
        if (pthread_create(&th, NULL, noopWorker, (void*)(uintptr_t)(i + 1ULL)) != 0) {
            rc = -1;
            break;
        }
        if (pthread_join(th, &ret) != 0) {
            rc = -1;
            break;
        }
        g_sink += (uint64_t)(uintptr_t)ret;
    }
    const uint64_t t1 = readTscEnd();

    benchReport("pthread_create_join", iters, t1 - t0, 0ULL, rc);
}

/// @brief Measure anonymous 4 KiB `mmap`, touch, and `munmap` latency.
static void benchMmapMunmap4k(void)
{
    const uint64_t iters = 300ULL;
    const size_t size    = 4096U;
    int rc               = 0;
    benchStart("mmap_munmap_4k");

    for (uint64_t i = 0ULL; i < 8ULL; ++i) {
        void* p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (p == MAP_FAILED) {
            rc = -1;
            break;
        }
        ((volatile uint8_t*)p)[0] = (uint8_t)i;
        g_sink += ((volatile uint8_t*)p)[0];
        if (munmap(p, size) != 0) {
            rc = -1;
            break;
        }
    }

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters && rc == 0; ++i) {
        void* p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (p == MAP_FAILED) {
            rc = -1;
            break;
        }
        ((volatile uint8_t*)p)[0] = (uint8_t)i;
        g_sink += ((volatile uint8_t*)p)[0];
        if (munmap(p, size) != 0) {
            rc = -1;
            break;
        }
    }
    const uint64_t t1 = readTscEnd();

    benchReport("mmap_munmap_4k", iters, t1 - t0, 0ULL, rc);
}

/// @brief Measure anonymous 64 KiB `mmap`, touch all 16 pages, and `munmap` latency.
static void benchMmapMunmap64k(void)
{
    const uint64_t iters = 100ULL;
    const size_t size    = 65536U;
    int rc               = 0;
    benchStart("mmap_munmap_64k");

    void* warm = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (warm == MAP_FAILED) {
        rc = -1;
    } else {
        for (size_t off = 0U; off < size; off += 4096U)
            ((volatile uint8_t*)warm)[off] = 1U;
        if (munmap(warm, size) != 0)
            rc = -1;
    }

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters && rc == 0; ++i) {
        void* p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (p == MAP_FAILED) {
            rc = -1;
            break;
        }
        volatile uint8_t* bytes = (volatile uint8_t*)p;
        for (size_t off = 0U; off < size; off += 4096U) {
            bytes[off] = (uint8_t)(i + off);
            g_sink += bytes[off];
        }
        if (munmap(p, size) != 0) {
            rc = -1;
            break;
        }
    }
    const uint64_t t1 = readTscEnd();

    benchReport("mmap_munmap_64k", iters, t1 - t0, (uint64_t)size, rc);
}

/// @brief Measure `mprotect` permission toggle latency on a 4 KiB anonymous page.
static void benchMprotect4k(void)
{
    const uint64_t iters = 500ULL;
    const size_t size    = 4096U;
    int rc               = 0;
    benchStart("mprotect_4k");

    void* p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) {
        benchReport("mprotect_4k", iters, 0ULL, 0ULL, -1);
        return;
    }
    ((volatile uint8_t*)p)[0] = 0x5AU;

    for (uint64_t i = 0ULL; i < 8ULL; ++i) {
        if (mprotect(p, size, PROT_READ) != 0 || mprotect(p, size, PROT_READ | PROT_WRITE) != 0) {
            rc = -1;
            break;
        }
    }

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters && rc == 0; ++i) {
        if (mprotect(p, size, PROT_READ) != 0) {
            rc = -1;
            break;
        }
        g_sink += ((volatile uint8_t*)p)[0];
        if (mprotect(p, size, PROT_READ | PROT_WRITE) != 0) {
            rc = -1;
            break;
        }
        ((volatile uint8_t*)p)[0] = (uint8_t)i;
    }
    const uint64_t t1 = readTscEnd();

    munmap(p, size);
    benchReport("mprotect_4k", iters, t1 - t0, 0ULL, rc);
}

/// @brief Measure Copy-on-Write `fork()` + `_exit(0)` + `waitpid()` latency.
static void benchForkWaitCow(void)
{
    const uint64_t iters = 20ULL;
    int rc               = 0;
    benchStart("fork_wait_cow");

    pid_t wp = fork();
    if (wp == 0)
        _exit(0);
    int status = 0;
    if (wp < 0 || waitpid(wp, &status, 0) != wp || !WIFEXITED(status) || WEXITSTATUS(status) != 0)
        rc = -1;

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters && rc == 0; ++i) {
        const pid_t pid = fork();
        if (pid < 0) {
            rc = -1;
            break;
        }
        if (pid == 0)
            _exit(0);
        if (waitpid(pid, &status, 0) != pid || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
            rc = -1;
            break;
        }
    }
    const uint64_t t1 = readTscEnd();

    benchReport("fork_wait_cow", iters, t1 - t0, 0ULL, rc);
}

/// @brief Measure `fork()` + `execve("/bin/true")` + `waitpid()` latency.
static void benchForkExecTrue(void)
{
    const uint64_t iters = 10ULL;
    char* const argv[]   = { (char*)"/bin/true", NULL };
    char* const envp[]   = { (char*)"PATH=/bin:/usr/bin", NULL };
    int rc               = 0;
    benchStart("fork_exec_true");

    pid_t wp = fork();
    if (wp == 0) {
        execve("/bin/true", argv, envp);
        _exit(127);
    }
    int status = 0;
    if (wp < 0 || waitpid(wp, &status, 0) != wp || !WIFEXITED(status) || WEXITSTATUS(status) != 0)
        rc = -1;

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters && rc == 0; ++i) {
        const pid_t pid = fork();
        if (pid < 0) {
            rc = -1;
            break;
        }
        if (pid == 0) {
            execve("/bin/true", argv, envp);
            _exit(127);
        }
        if (waitpid(pid, &status, 0) != pid || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
            rc = -1;
            break;
        }
    }
    const uint64_t t1 = readTscEnd();

    benchReport("fork_exec_true", iters, t1 - t0, 0ULL, rc);
}

/// @brief Shared descriptor state for 2-thread pipe and UNIX socket ping-pong tests.
struct FdPingPongState {
    /// @brief File descriptor read by the worker thread.
    int workerReadFd;
    /// @brief File descriptor written by the worker thread.
    int workerWriteFd;
    /// @brief Payload size per message in bytes.
    size_t msgBytes;
    /// @brief Total message echoes (warmup + timed iterations).
    uint64_t totalRounds;
    /// @brief Non-zero if the worker encounters an I/O error.
    int err;
};

/// @brief Worker thread echoing fixed-size messages back to the main thread.
/// @param arg Pointer to `FdPingPongState`.
/// @return Always `NULL`.
static void* fdPingPongWorker(void* arg)
{
    struct FdPingPongState* st = (struct FdPingPongState*)arg;
    uint8_t buf[64];
    for (uint64_t i = 0ULL; i < st->totalRounds; ++i) {
        if (readAll(st->workerReadFd, buf, st->msgBytes) != 0) {
            st->err = -1;
            return NULL;
        }
        if (writeAll(st->workerWriteFd, buf, st->msgBytes) != 0) {
            st->err = -1;
            return NULL;
        }
    }
    return NULL;
}

/// @brief Measure 2-thread 1-byte ping-pong latency across two POSIX pipes.
static void benchPipePingpong1b(void)
{
    const uint64_t warmup = 8ULL;
    const uint64_t iters  = 200ULL;
    int p2w[2]            = { -1, -1 };
    int w2p[2]            = { -1, -1 };
    benchStart("pipe_pingpong_1b");
    if (pipe(p2w) != 0 || pipe(w2p) != 0) {
        if (p2w[0] >= 0) {
            close(p2w[0]);
            close(p2w[1]);
        }
        if (w2p[0] >= 0) {
            close(w2p[0]);
            close(w2p[1]);
        }
        benchReport("pipe_pingpong_1b", iters, 0ULL, 1ULL, -1);
        return;
    }

    struct FdPingPongState st = { p2w[0], w2p[1], 1U, warmup + iters, 0 };
    pthread_t worker;
    if (pthread_create(&worker, NULL, fdPingPongWorker, &st) != 0) {
        close(p2w[0]);
        close(p2w[1]);
        close(w2p[0]);
        close(w2p[1]);
        benchReport("pipe_pingpong_1b", iters, 0ULL, 1ULL, -1);
        return;
    }

    uint8_t byte = 0x42U;
    uint8_t rx   = 0U;
    int rc       = 0;
    for (uint64_t i = 0ULL; i < warmup; ++i) {
        if (writeAll(p2w[1], &byte, 1U) != 0 || readAll(w2p[0], &rx, 1U) != 0) {
            rc = -1;
            break;
        }
    }

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters && rc == 0; ++i) {
        byte = (uint8_t)i;
        if (writeAll(p2w[1], &byte, 1U) != 0 || readAll(w2p[0], &rx, 1U) != 0) {
            rc = -1;
            break;
        }
        g_sink += rx;
    }
    const uint64_t t1 = readTscEnd();

    pthread_join(worker, NULL);
    close(p2w[0]);
    close(p2w[1]);
    close(w2p[0]);
    close(w2p[1]);
    benchReport("pipe_pingpong_1b", iters, t1 - t0, 1ULL, (rc != 0 || st.err != 0) ? -1 : 0);
}

/// @brief Measure single-thread 2 KiB write+read throughput through a POSIX pipe.
static void benchPipeRw2k(void)
{
    const uint64_t iters = 500ULL;
    const size_t chunk   = 2048U;
    int fds[2]           = { -1, -1 };
    int rc               = 0;
    benchStart("pipe_rw_2k");
    if (pipe(fds) != 0) {
        benchReport("pipe_rw_2k", iters, 0ULL, (uint64_t)chunk, -1);
        return;
    }

    for (uint64_t i = 0ULL; i < 8ULL; ++i) {
        if (writeAll(fds[1], g_ioBuf, chunk) != 0 || readAll(fds[0], g_ioRxBuf, chunk) != 0) {
            rc = -1;
            break;
        }
    }

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters && rc == 0; ++i) {
        if (writeAll(fds[1], g_ioBuf, chunk) != 0 || readAll(fds[0], g_ioRxBuf, chunk) != 0) {
            rc = -1;
            break;
        }
        g_sink += g_ioRxBuf[0];
    }
    const uint64_t t1 = readTscEnd();

    close(fds[0]);
    close(fds[1]);
    benchReport("pipe_rw_2k", iters, t1 - t0, (uint64_t)chunk, rc);
}

/// @brief Measure 4 KiB write+read loop latency on a file path.
/// @param name Benchmark name to report.
/// @param path Target file path (created and unlinked).
/// @param iters Timed write+read loop iterations.
static void benchFileRw4k(const char* name, const char* path, uint64_t iters)
{
    const size_t chunk = 4096U;
    int rc             = 0;
    benchStart(name);

    const int fd = open(path, O_CREAT | O_TRUNC | O_RDWR, 0644);
    if (fd < 0) {
        benchReport(name, iters, 0ULL, (uint64_t)chunk, -1);
        return;
    }

    for (uint64_t i = 0ULL; i < 4ULL; ++i) {
        if (lseek(fd, 0, SEEK_SET) != 0 || writeAll(fd, g_ioBuf, chunk) != 0 || lseek(fd, 0, SEEK_SET) != 0
            || readAll(fd, g_ioRxBuf, chunk) != 0) {
            rc = -1;
            break;
        }
    }

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters && rc == 0; ++i) {
        if (lseek(fd, 0, SEEK_SET) != 0 || writeAll(fd, g_ioBuf, chunk) != 0 || lseek(fd, 0, SEEK_SET) != 0
            || readAll(fd, g_ioRxBuf, chunk) != 0) {
            rc = -1;
            break;
        }
        g_sink += g_ioRxBuf[0];
    }
    const uint64_t t1 = readTscEnd();

    close(fd);
    unlink(path);
    benchReport(name, iters, t1 - t0, (uint64_t)chunk, rc);
}

/// @brief Measure 2-thread 64-byte ping-pong latency over `AF_UNIX` `SOCK_STREAM` socketpair.
static void benchUnixSockPingpong64b(void)
{
    const uint64_t warmup = 8ULL;
    const uint64_t iters  = 200ULL;
    const size_t msgBytes = 64U;
    int sv[2]             = { -1, -1 };
    benchStart("unix_sock_pingpong_64b");
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) {
        benchReport("unix_sock_pingpong_64b", iters, 0ULL, (uint64_t)msgBytes, -1);
        return;
    }

    struct FdPingPongState st = { sv[1], sv[1], msgBytes, warmup + iters, 0 };
    pthread_t worker;
    if (pthread_create(&worker, NULL, fdPingPongWorker, &st) != 0) {
        close(sv[0]);
        close(sv[1]);
        benchReport("unix_sock_pingpong_64b", iters, 0ULL, (uint64_t)msgBytes, -1);
        return;
    }

    uint8_t tx[64];
    uint8_t rx[64];
    memset(tx, 0x3CU, sizeof(tx));
    int rc = 0;
    for (uint64_t i = 0ULL; i < warmup; ++i) {
        if (writeAll(sv[0], tx, msgBytes) != 0 || readAll(sv[0], rx, msgBytes) != 0) {
            rc = -1;
            break;
        }
    }

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters && rc == 0; ++i) {
        tx[0] = (uint8_t)i;
        if (writeAll(sv[0], tx, msgBytes) != 0 || readAll(sv[0], rx, msgBytes) != 0) {
            rc = -1;
            break;
        }
        g_sink += rx[0];
    }
    const uint64_t t1 = readTscEnd();

    pthread_join(worker, NULL);
    close(sv[0]);
    close(sv[1]);
    benchReport("unix_sock_pingpong_64b", iters, t1 - t0, (uint64_t)msgBytes, (rc != 0 || st.err != 0) ? -1 : 0);
}

/// @brief Measure `AF_INET` `SOCK_DGRAM` 64-byte loopback round-trip latency via `net.elf`.
static void benchUdpLoopback64b(void)
{
    const uint64_t iters  = 200ULL;
    const size_t msgBytes = 64U;
    benchStart("udp_loopback_64b");

    const int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        benchReport("udp_loopback_64b", iters, 0ULL, (uint64_t)msgBytes, -1);
        return;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_port        = 0U;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(fd, (const struct sockaddr*)&addr, (socklen_t)sizeof(addr)) != 0) {
        close(fd);
        benchReport("udp_loopback_64b", iters, 0ULL, (uint64_t)msgBytes, -1);
        return;
    }

    socklen_t addrLen = (socklen_t)sizeof(addr);
    if (getsockname(fd, (struct sockaddr*)&addr, &addrLen) != 0) {
        close(fd);
        benchReport("udp_loopback_64b", iters, 0ULL, (uint64_t)msgBytes, -1);
        return;
    }

    uint8_t tx[64];
    uint8_t rx[64];
    memset(tx, 0x77U, sizeof(tx));
    int rc = 0;

    for (uint64_t i = 0ULL; i < 8ULL; ++i) {
        if (sendto(fd, tx, msgBytes, 0, (const struct sockaddr*)&addr, addrLen) != (ssize_t)msgBytes
            || recvfrom(fd, rx, msgBytes, 0, NULL, NULL) != (ssize_t)msgBytes) {
            rc = -1;
            break;
        }
    }

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters && rc == 0; ++i) {
        tx[0] = (uint8_t)i;
        if (sendto(fd, tx, msgBytes, 0, (const struct sockaddr*)&addr, addrLen) != (ssize_t)msgBytes
            || recvfrom(fd, rx, msgBytes, 0, NULL, NULL) != (ssize_t)msgBytes) {
            rc = -1;
            break;
        }
        g_sink += rx[0];
    }
    const uint64_t t1 = readTscEnd();

    close(fd);
    benchReport("udp_loopback_64b", iters, t1 - t0, (uint64_t)msgBytes, rc);
}

/// @brief Measure `libc` 64-byte `malloc()` + touch + `free()` latency.
static void benchLibcMallocFree64b(void)
{
    const uint64_t iters = 10000ULL;
    int rc               = 0;
    benchStart("libc_malloc_free_64b");

    for (uint64_t i = 0ULL; i < 64ULL; ++i) {
        uint8_t* p = (uint8_t*)malloc(64U);
        if (!p) {
            rc = -1;
            break;
        }
        p[0] = (uint8_t)i;
        g_sink += p[0];
        free(p);
    }

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters && rc == 0; ++i) {
        uint8_t* p = (uint8_t*)malloc(64U);
        if (!p) {
            rc = -1;
            break;
        }
        ((volatile uint8_t*)p)[0] = (uint8_t)i;
        g_sink += ((volatile uint8_t*)p)[0];
        free(p);
    }
    const uint64_t t1 = readTscEnd();

    benchReport("libc_malloc_free_64b", iters, t1 - t0, 64ULL, rc);
}

/// @brief Measure `libc` `memcpy()` throughput over 64 KiB (`-fno-builtin`).
static void benchLibcMemcpy64k(void)
{
    const uint64_t iters = 2000ULL;
    const size_t size    = sizeof(g_copySrc);
    benchStart("libc_memcpy_64k");

    for (uint64_t i = 0ULL; i < 16ULL; ++i) {
        memcpy(g_copyDst, g_copySrc, size);
        asm volatile("" : : "r"(g_copyDst) : "memory");
    }

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters; ++i) {
        memcpy(g_copyDst, g_copySrc, size);
        asm volatile("" : : "r"(g_copyDst) : "memory");
    }
    const uint64_t t1 = readTscEnd();

    g_sink += g_copyDst[0] + g_copyDst[size - 1U];
    benchReport("libc_memcpy_64k", iters, t1 - t0, (uint64_t)size, 0);
}

/// @brief Measure `libc` `memset()` throughput over 64 KiB (`-fno-builtin`).
static void benchLibcMemset64k(void)
{
    const uint64_t iters = 2000ULL;
    const size_t size    = sizeof(g_copyDst);
    benchStart("libc_memset_64k");

    for (uint64_t i = 0ULL; i < 16ULL; ++i) {
        memset(g_copyDst, (int)(i & 0xFFU), size);
        asm volatile("" : : "r"(g_copyDst) : "memory");
    }

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters; ++i) {
        memset(g_copyDst, (int)(i & 0xFFU), size);
        asm volatile("" : : "r"(g_copyDst) : "memory");
    }
    const uint64_t t1 = readTscEnd();

    g_sink += g_copyDst[0] + g_copyDst[size - 1U];
    benchReport("libc_memset_64k", iters, t1 - t0, (uint64_t)size, 0);
}

/// @brief Measure `libc` `snprintf()` formatting latency.
static void benchLibcSnprintf(void)
{
    const uint64_t iters = 2000ULL;
    char buf[128];
    int rc = 0;
    benchStart("libc_snprintf");

    for (uint64_t i = 0ULL; i < 16ULL; ++i) {
        const int n
            = snprintf(buf, sizeof(buf), "pid=%d val=%llu str=%s", 42, (unsigned long long)(i * 12345ULL), "victorios");
        if (n <= 0)
            rc = -1;
    }

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters && rc == 0; ++i) {
        const int n = snprintf(buf, sizeof(buf), "pid=%d val=%llu str=%s", (int)(i % 1000ULL),
            (unsigned long long)(i * 12345ULL), "victorios");
        if (n <= 0) {
            rc = -1;
            break;
        }
        g_sink += (uint64_t)n + (uint8_t)buf[0];
    }
    const uint64_t t1 = readTscEnd();

    benchReport("libc_snprintf", iters, t1 - t0, 0ULL, rc);
}

/// @brief Benchmark suite entry point.
/// @return Zero when all benchmarks pass, non-zero otherwise.
int main(void)
{
    for (size_t i = 0U; i < sizeof(g_copySrc); ++i)
        g_copySrc[i] = (uint8_t)(i * 131U + 17U);
    for (size_t i = 0U; i < sizeof(g_ioBuf); ++i)
        g_ioBuf[i] = (uint8_t)(i * 37U + 9U);

    printf("[BENCH] READY\n");
    fflush(stdout);

    benchCalibAluLoop();
    benchCalibMemSweep64k();
    benchSyscallGettid();
    benchSyscallGetticks();
    benchVdsoClockGettime();
    benchSchedYield();
    benchIpcPosixGetuid();
    benchIpcParallel4ProcGetuid();
    benchIpcVfsStat();
    benchIpcParallel4ProcVfsStat();
    benchPthreadMutexUncontended();
    benchPthreadCondPingpong();
    benchPthreadCreateJoin();
    benchMmapMunmap4k();
    benchMmapMunmap64k();
    benchMprotect4k();
    benchForkWaitCow();
    benchForkExecTrue();
    benchPipePingpong1b();
    benchPipeRw2k();
    benchFileRw4k("vfs_tmp_rw_4k", "/tmp/bench_vfs", 200ULL);
    benchFileRw4k("ext2_mnt_rw_4k", "/mnt/bench_ext2", 64ULL);
    benchUnixSockPingpong64b();
    benchUdpLoopback64b();
    benchLibcMallocFree64b();
    benchLibcMemcpy64k();
    benchLibcMemset64k();
    benchLibcSnprintf();

    printf("[BENCH] SUMMARY passed=%d failed=%d\n", g_passed, g_failed);
    fflush(stdout);
    return g_failed == 0 ? 0 : 1;
}
