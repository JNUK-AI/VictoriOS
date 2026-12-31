/// @file driver_bench.c
/// @brief Standalone Ring-3 driver microbenchmark suite for VictoriOS.

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sched.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

/// @brief Global volatile sink preventing dead-code elimination.
static volatile uint64_t g_sink = 0ULL;

/// @brief Total passed benchmark count.
static int g_passed = 0;

/// @brief Total failed benchmark count.
static int g_failed = 0;

/// @brief Static 32 KiB buffer for block and audio I/O benchmarks.
static uint8_t g_ioBuf[32768];

/// @brief Static 32 KiB receive buffer for block read benchmarks.
static uint8_t g_rxBuf[32768];

/// @brief Wire-compatible opcode values matching `PlatformGpuOp`.
enum { kGpuOpQueryInfo = 1U, kGpuOpAllocBuffer = 2U, kGpuOpFreeBuffer = 3U, kGpuOpSubmitDispatch = 4U };

/// @brief Wire-compatible 128-byte request matching `PlatformGpuRequest`.
typedef struct {
    /// @brief Requested `PlatformGpuOp` opcode.
    uint32_t op;
    /// @brief Target GPU index (`0..3` GK107GL, `4` Ellesmere).
    uint32_t gpuIndex;
    /// @brief Buffer handle or shader GPU virtual address.
    uint64_t handleOrVa;
    /// @brief Buffer byte size or scanout VRAM offset.
    uint64_t sizeOrOffset;
    /// @brief Global work-group X dimension.
    uint32_t gridX;
    /// @brief Local work-group X dimension.
    uint32_t groupX;
    /// @brief Local work-group Y dimension.
    uint32_t groupY;
    /// @brief Local work-group Z dimension.
    uint32_t groupZ;
    /// @brief Global work-group Y dimension.
    uint32_t gridY;
    /// @brief Global work-group Z dimension.
    uint32_t gridZ;
    /// @brief Count of valid handles in `boundHandles`.
    uint32_t boundCount;
    /// @brief Dynamic shared memory bytes per work-group.
    uint32_t sharedMemBytes;
    /// @brief Bound buffer handles for compute dispatch.
    uint64_t boundHandles[4];
    /// @brief Reserved tail bytes.
    uint8_t reserved[40];
} GpuRequestWire;

_Static_assert(sizeof(GpuRequestWire) == 128U, "GpuRequestWire must be 128 bytes");

/// @brief Wire-compatible 64-byte reply matching `PlatformGpuReply`.
typedef struct {
    /// @brief Zero on success, or negative errno.
    int32_t status;
    /// @brief Non-zero when hardware ring is ready.
    uint8_t ready;
    /// @brief PCI bus number.
    uint8_t bus;
    /// @brief PCI device number.
    uint8_t device;
    /// @brief PCI function number.
    uint8_t function;
    /// @brief Allocated buffer handle or fence sequence value.
    uint64_t value;
    /// @brief Cumulative submitted dispatches.
    uint64_t dispatches;
    /// @brief Active buffer allocation count.
    uint32_t liveBuffers;
    /// @brief Vendor identifier.
    uint16_t vendorId;
    /// @brief Device identifier.
    uint16_t deviceId;
    /// @brief Reserved padding bytes.
    uint8_t pad[32];
} GpuReplyWire;

_Static_assert(sizeof(GpuReplyWire) == 64U, "GpuReplyWire must be 64 bytes");

/// @brief Read serialized `RDTSC` timestamp before a timed window.
/// @return 64-bit timestamp counter value.
static inline uint64_t readTscStart(void)
{
    uint32_t lo = 0U;
    uint32_t hi = 0U;
    asm volatile("lfence\n\trdtsc" : "=a"(lo), "=d"(hi) : : "memory");
    return ((uint64_t)hi << 32) | (uint64_t)lo;
}

/// @brief Read serialized `RDTSC` timestamp after a timed window.
/// @return 64-bit timestamp counter value.
static inline uint64_t readTscEnd(void)
{
    uint32_t lo = 0U;
    uint32_t hi = 0U;
    asm volatile("lfence\n\trdtsc" : "=a"(lo), "=d"(hi) : : "memory");
    return ((uint64_t)hi << 32) | (uint64_t)lo;
}

/// @brief Emit the start marker for one benchmark.
/// @param name Benchmark identifier string.
static void benchStart(const char* name)
{
    printf("[BENCH] START %s\n", name);
    fflush(stdout);
}

/// @brief Emit the result line for one benchmark and update totals.
/// @param name Benchmark identifier string.
/// @param iters Timed iteration count.
/// @param totalCycles Elapsed `RDTSC` cycles.
/// @param bytesPerOp Bytes processed per iteration.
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

/// @brief Emit a skip marker for an optional hardware benchmark.
/// @param name Benchmark identifier string.
/// @param reason Short reason string without spaces.
static void benchSkip(const char* name, const char* reason)
{
    printf("[BENCH] SKIP %s reason=%s\n", name, reason);
    fflush(stdout);
}

/// @brief Write exactly `len` bytes to `fd`, retrying partial writes.
/// @param fd Open writable file descriptor.
/// @param buf Source buffer.
/// @param len Byte count to write.
/// @return Zero on success, or `-1` on error.
static int writeAll(int fd, const uint8_t* buf, size_t len)
{
    size_t off = 0U;
    while (off < len) {
        const ssize_t n = write(fd, buf + off, len - off);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (n == 0)
            return -1;
        off += (size_t)n;
    }
    return 0;
}

/// @brief Read exactly `len` bytes from `fd`, retrying partial reads.
/// @param fd Open readable file descriptor.
/// @param buf Destination buffer.
/// @param len Byte count to read.
/// @return Zero on success, or `-1` on error.
static int readAll(int fd, uint8_t* buf, size_t len)
{
    size_t off = 0U;
    while (off < len) {
        const ssize_t n = read(fd, buf + off, len - off);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (n == 0)
            return -1;
        off += (size_t)n;
    }
    return 0;
}

/// @brief Benchmark sequential `ext2` block write and read over `c610_ahci`.
/// @param wName Write benchmark name.
/// @param rName Read benchmark name.
/// @param path Temporary file path under `/mnt`.
/// @param blockSize Transfer size per iteration in bytes.
/// @param iters Timed iteration count.
static void benchAhciExt2(const char* wName, const char* rName, const char* path, size_t blockSize, uint64_t iters)
{
    unlink(path);
    int fd = open(path, O_CREAT | O_RDWR | O_TRUNC, 0644);
    if (fd < 0) {
        benchStart(wName);
        benchReport(wName, iters, 0ULL, (uint64_t)blockSize, -1);
        benchStart(rName);
        benchReport(rName, iters, 0ULL, (uint64_t)blockSize, -1);
        return;
    }

    int wrc = 0;
    benchStart(wName);
    const uint64_t wt0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters; ++i) {
        g_ioBuf[0] = (uint8_t)i;
        if (writeAll(fd, g_ioBuf, blockSize) != 0) {
            wrc = -1;
            break;
        }
    }
    if (wrc == 0 && fsync(fd) != 0)
        wrc = -1;
    const uint64_t wt1 = readTscEnd();
    benchReport(wName, iters, wt1 - wt0, (uint64_t)blockSize, wrc);

    int rrc = 0;
    benchStart(rName);
    if (lseek(fd, 0, SEEK_SET) != 0)
        rrc = -1;
    const uint64_t rt0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters && rrc == 0; ++i) {
        if (readAll(fd, g_rxBuf, blockSize) != 0) {
            rrc = -1;
            break;
        }
        g_sink += g_rxBuf[0];
    }
    const uint64_t rt1 = readTscEnd();
    benchReport(rName, iters, rt1 - rt0, (uint64_t)blockSize, rrc);

    close(fd);
    unlink(path);
}

/// @brief Benchmark `UDP` transmit through the active hardware `NIC` TX ring.
/// @param name Benchmark identifier string.
/// @param payloadSize Packet payload length in bytes.
/// @param iters Timed packet count.
static void benchNetUdpTx(const char* name, size_t payloadSize, uint64_t iters)
{
    benchStart(name);
    const int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        benchReport(name, iters, 0ULL, (uint64_t)payloadSize, -1);
        return;
    }

    struct sockaddr_in dst;
    memset(&dst, 0, sizeof(dst));
    dst.sin_family      = AF_INET;
    dst.sin_port        = htons(9U);
    dst.sin_addr.s_addr = inet_addr("10.0.2.2");

    int rc = 0;
    for (uint64_t w = 0ULL; w < 4ULL; ++w) {
        (void)sendto(fd, g_ioBuf, payloadSize, 0, (const struct sockaddr*)&dst, (socklen_t)sizeof(dst));
        (void)sched_yield();
    }

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters; ++i) {
        g_ioBuf[0]        = (uint8_t)i;
        const ssize_t got = sendto(fd, g_ioBuf, payloadSize, 0, (const struct sockaddr*)&dst, (socklen_t)sizeof(dst));
        if (got != (ssize_t)payloadSize) {
            rc = -1;
            break;
        }
    }
    const uint64_t t1 = readTscEnd();

    close(fd);
    benchReport(name, iters, t1 - t0, (uint64_t)payloadSize, rc);
}

/// @brief Benchmark `AF_INET` `SOCK_DGRAM` 64-byte loopback round-trip latency.
static void benchNetUdpLoopback64b(void)
{
    const uint64_t iters  = 200ULL;
    const size_t msgBytes = 64U;
    benchStart("net_udp_loopback_64b");

    const int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        benchReport("net_udp_loopback_64b", iters, 0ULL, (uint64_t)msgBytes, -1);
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
        benchReport("net_udp_loopback_64b", iters, 0ULL, (uint64_t)msgBytes, -1);
        return;
    }

    int rc = 0;
    for (uint64_t i = 0ULL; i < 8ULL; ++i) {
        if (sendto(fd, g_ioBuf, msgBytes, 0, (const struct sockaddr*)&addr, addrLen) != (ssize_t)msgBytes
            || recvfrom(fd, g_rxBuf, msgBytes, 0, NULL, NULL) != (ssize_t)msgBytes) {
            rc = -1;
            break;
        }
    }

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters && rc == 0; ++i) {
        g_ioBuf[0] = (uint8_t)i;
        if (sendto(fd, g_ioBuf, msgBytes, 0, (const struct sockaddr*)&addr, addrLen) != (ssize_t)msgBytes
            || recvfrom(fd, g_rxBuf, msgBytes, 0, NULL, NULL) != (ssize_t)msgBytes) {
            rc = -1;
            break;
        }
        g_sink += g_rxBuf[0];
    }
    const uint64_t t1 = readTscEnd();

    close(fd);
    benchReport("net_udp_loopback_64b", iters, t1 - t0, (uint64_t)msgBytes, rc);
}

/// @brief Benchmark opening, reading, and closing `/proc/ras`.
static void benchRasProcRead(void)
{
    const uint64_t iters = 200ULL;
    benchStart("ras_proc_read");

    char buf[1024];
    size_t lastBytes = 0U;
    int rc           = 0;

    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters; ++i) {
        const int fd = open("/proc/ras", O_RDONLY);
        if (fd < 0) {
            rc = -1;
            break;
        }
        const ssize_t n = read(fd, buf, sizeof(buf));
        close(fd);
        if (n <= 0) {
            rc = -1;
            break;
        }
        lastBytes = (size_t)n;
        g_sink += (uint64_t)(uint8_t)buf[0];
    }
    const uint64_t t1 = readTscEnd();

    benchReport("ras_proc_read", iters, t1 - t0, (uint64_t)lastBytes, rc);
}

/// @brief Benchmark `stat()` across platform character device nodes.
static void benchDevStatCharNodes(void)
{
    const uint64_t iters      = 500ULL;
    static const char* kNodes = "/dev/audio0";
    static const char* kPaths[3];
    kPaths[0] = kNodes;
    kPaths[1] = "/dev/gpu0";
    kPaths[2] = "/dev/ellesmere0";

    benchStart("dev_stat_char_nodes");
    struct stat st;
    int rc            = 0;
    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters; ++i) {
        for (size_t p = 0U; p < 3U; ++p) {
            if (stat(kPaths[p], &st) != 0 || !S_ISCHR(st.st_mode)) {
                rc = -1;
                break;
            }
            g_sink += (uint64_t)st.st_ino;
        }
        if (rc != 0)
            break;
    }
    const uint64_t t1 = readTscEnd();
    benchReport("dev_stat_char_nodes", iters, t1 - t0, 0ULL, rc);
}

/// @brief Benchmark non-blocking `poll()` on `/dev/input0` (`drv.elf` IRQ + Boot-HID poll).
static void benchInputPollNonblock(void)
{
    const uint64_t iters = 200ULL;
    const int fd         = open("/dev/input0", O_RDONLY | O_NONBLOCK);
    if (fd < 0) {
        benchSkip("input_poll_nonblock", "no_input_dev");
        return;
    }
    benchStart("input_poll_nonblock");

    struct pollfd pfd;
    pfd.fd      = fd;
    pfd.events  = POLLIN;
    pfd.revents = 0;

    int rc            = 0;
    const uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < iters; ++i) {
        pfd.revents = 0;
        if (poll(&pfd, 1U, 0) < 0) {
            rc = -1;
            break;
        }
        g_sink += (uint64_t)pfd.revents;
    }
    const uint64_t t1 = readTscEnd();

    close(fd);
    benchReport("input_poll_nonblock", iters, t1 - t0, 0ULL, rc);
}

/// @brief Benchmark `HDA` `PCM` writes and status reads over `/dev/audio0`.
static void benchHdaAudio(void)
{
    const int fd = open("/dev/audio0", O_RDWR);
    if (fd < 0) {
        benchSkip("hda_pcm_write_1k", "no_audio_dev");
        benchSkip("hda_pcm_write_4k", "no_audio_dev");
        benchSkip("hda_status_read", "no_audio_dev");
        return;
    }

    int rc = 0;
    benchStart("hda_pcm_write_1k");
    uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < 200ULL; ++i) {
        g_ioBuf[0] = (uint8_t)i;
        if (writeAll(fd, g_ioBuf, 1024U) != 0) {
            rc = -1;
            break;
        }
    }
    uint64_t t1 = readTscEnd();
    benchReport("hda_pcm_write_1k", 200ULL, t1 - t0, 1024ULL, rc);

    rc = 0;
    benchStart("hda_pcm_write_4k");
    t0 = readTscStart();
    for (uint64_t i = 0ULL; i < 100ULL; ++i) {
        g_ioBuf[0] = (uint8_t)i;
        if (writeAll(fd, g_ioBuf, 4096U) != 0) {
            rc = -1;
            break;
        }
    }
    t1 = readTscEnd();
    benchReport("hda_pcm_write_4k", 100ULL, t1 - t0, 4096ULL, rc);

    char statusBuf[256];
    size_t lastLen = 0U;
    rc             = 0;
    benchStart("hda_status_read");
    t0 = readTscStart();
    for (uint64_t i = 0ULL; i < 200ULL; ++i) {
        if (lseek(fd, 0, SEEK_SET) != 0) {
            rc = -1;
            break;
        }
        const ssize_t n = read(fd, statusBuf, sizeof(statusBuf));
        if (n <= 0) {
            rc = -1;
            break;
        }
        lastLen = (size_t)n;
        g_sink += (uint64_t)(uint8_t)statusBuf[0];
    }
    t1 = readTscEnd();
    benchReport("hda_status_read", 200ULL, t1 - t0, (uint64_t)lastLen, rc);

    close(fd);
}

/// @brief Execute one `PlatformGpuRequest` write and `PlatformGpuReply` read round-trip.
/// @param fd Open GPU device descriptor.
/// @param req Request payload to transmit.
/// @param rep Reply structure populated on success.
/// @return Zero on success, or `-1` on I/O or device error.
static int gpuRoundTrip(int fd, const GpuRequestWire* req, GpuReplyWire* rep)
{
    if (writeAll(fd, (const uint8_t*)req, sizeof(*req)) != 0)
        return -1;
    if (lseek(fd, 0, SEEK_SET) != 0)
        return -1;
    if (readAll(fd, (uint8_t*)rep, sizeof(*rep)) != 0)
        return -1;
    return rep->status == 0 ? 0 : -1;
}

/// @brief Benchmark `QueryInfo`, `AllocBuffer`/`FreeBuffer`, and `SubmitDispatch` on one GPU.
/// @param path Device path (`/dev/gpu0` or `/dev/ellesmere0`).
/// @param prefix Metric name prefix (`gk107gl` or `ellesmere`).
/// @param gpuIndex Wire `gpuIndex` (`0..4`).
static void benchSingleGpu(const char* path, const char* prefix, uint32_t gpuIndex)
{
    char nQuery[64];
    char nAlloc[64];
    char nDisp[64];
    snprintf(nQuery, sizeof(nQuery), "%s_query_info", prefix);
    snprintf(nAlloc, sizeof(nAlloc), "%s_alloc_free_buf", prefix);
    snprintf(nDisp, sizeof(nDisp), "%s_submit_dispatch", prefix);

    const int fd = open(path, O_RDWR);
    if (fd < 0) {
        benchSkip(nQuery, "no_gpu_dev");
        benchSkip(nAlloc, "no_gpu_dev");
        benchSkip(nDisp, "no_gpu_dev");
        return;
    }

    GpuRequestWire req;
    GpuReplyWire rep;
    memset(&req, 0, sizeof(req));
    req.op       = kGpuOpQueryInfo;
    req.gpuIndex = gpuIndex;

    int rc = 0;
    benchStart(nQuery);
    uint64_t t0 = readTscStart();
    for (uint64_t i = 0ULL; i < 200ULL; ++i) {
        if (gpuRoundTrip(fd, &req, &rep) != 0) {
            rc = -1;
            break;
        }
        g_sink += (uint64_t)rep.deviceId;
    }
    uint64_t t1 = readTscEnd();
    benchReport(nQuery, 200ULL, t1 - t0, (uint64_t)sizeof(req), rc);

    rc = 0;
    benchStart(nAlloc);
    t0 = readTscStart();
    for (uint64_t i = 0ULL; i < 100ULL; ++i) {
        memset(&req, 0, sizeof(req));
        req.op           = kGpuOpAllocBuffer;
        req.gpuIndex     = gpuIndex;
        req.sizeOrOffset = 4096ULL;
        if (gpuRoundTrip(fd, &req, &rep) != 0) {
            rc = -1;
            break;
        }
        const uint64_t handle = rep.value;
        memset(&req, 0, sizeof(req));
        req.op         = kGpuOpFreeBuffer;
        req.gpuIndex   = gpuIndex;
        req.handleOrVa = handle;
        if (gpuRoundTrip(fd, &req, &rep) != 0) {
            rc = -1;
            break;
        }
    }
    t1 = readTscEnd();
    benchReport(nAlloc, 100ULL, t1 - t0, 4096ULL, rc);

    memset(&req, 0, sizeof(req));
    req.op         = kGpuOpSubmitDispatch;
    req.gpuIndex   = gpuIndex;
    req.handleOrVa = 0x100000ULL;
    req.gridX      = 1U;
    req.groupX     = 64U;
    rc             = 0;
    benchStart(nDisp);
    t0 = readTscStart();
    for (uint64_t i = 0ULL; i < 100ULL; ++i) {
        if (gpuRoundTrip(fd, &req, &rep) != 0) {
            rc = -1;
            break;
        }
        g_sink += rep.value;
    }
    t1 = readTscEnd();
    benchReport(nDisp, 100ULL, t1 - t0, (uint64_t)sizeof(req), rc);

    close(fd);
}

/// @brief Driver benchmark entry point.
/// @return Zero when all executed benchmarks pass.
int main(void)
{
    for (size_t i = 0U; i < sizeof(g_ioBuf); ++i)
        g_ioBuf[i] = (uint8_t)(i * 37U + 11U);

    printf("[BENCH] READY\n");
    fflush(stdout);

    benchAhciExt2("ahci_ext2_write_4k", "ahci_ext2_read_4k", "/mnt/drv_bench_4k.bin", 4096U, 64ULL);
    benchAhciExt2("ahci_ext2_write_32k", "ahci_ext2_read_32k", "/mnt/drv_bench_32k.bin", 32768U, 8ULL);
    benchNetUdpTx("net_udp_tx_64b", 64U, 200ULL);
    benchNetUdpTx("net_udp_tx_1024b", 1024U, 100ULL);
    benchNetUdpLoopback64b();
    benchRasProcRead();
    benchDevStatCharNodes();
    benchInputPollNonblock();
    benchHdaAudio();
    benchSingleGpu("/dev/gpu0", "gk107gl", 0U);
    benchSingleGpu("/dev/ellesmere0", "ellesmere", 4U);

    printf("[BENCH] SUMMARY passed=%d failed=%d\n", g_passed, g_failed);
    fflush(stdout);
    return g_failed == 0 ? 0 : 1;
}
