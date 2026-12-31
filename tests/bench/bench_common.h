#pragma once

/// @file bench_common.h
/// @brief Shared timing, syscall, and reporting helpers for Ring-3 benchmark modules.

#include <stddef.h>
#include <stdint.h>

/// @brief Global volatile sink preventing dead-code elimination of benchmark values.
extern volatile uint64_t g_sink;

/// @brief Shared 4 kB source buffer for file and pipe I/O benchmarks.
extern uint8_t g_ioBuf[4096];

/// @brief Shared 4 kB receive buffer for file and pipe I/O benchmarks.
extern uint8_t g_ioRxBuf[4096];

/// @brief Read serialised `RDTSC` timestamp before a benchmark window.
/// @return 64-bit hardware timestamp counter value.
static inline uint64_t readTscStart(void)
{
    uint32_t lo = 0U;
    uint32_t hi = 0U;
    asm volatile("lfence\n\trdtsc" : "=a"(lo), "=d"(hi) : : "memory");
    return ((uint64_t)hi << 32) | (uint64_t)lo;
}

/// @brief Read serialised `RDTSC` timestamp after a benchmark window.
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
    int64_t result                      = (int64_t)number;
    uint64_t rdiVal                     = arg0;
    uint64_t rsiVal                     = arg1;
    uint64_t rdxVal                     = arg2;
    register uint64_t r10Val asm("r10") = 0ULL;
    asm volatile("syscall"
        : "+a"(result), "+D"(rdiVal), "+S"(rsiVal), "+d"(rdxVal), "+r"(r10Val)
        :
        : "rcx", "r8", "r9", "r11", "memory");
    return result;
}

/// @brief Emit the start marker for one benchmark.
/// @param name Benchmark identifier string.
void benchStart(const char* name);

/// @brief Emit the result line for one benchmark and update pass or fail totals.
/// @param name Benchmark identifier string.
/// @param iters Number of timed iterations executed.
/// @param totalCycles Elapsed `RDTSC` cycles across all timed iterations.
/// @param bytesPerOp Bytes processed per iteration, or zero for latency tests.
/// @param rc Zero on success, non-zero on failure.
void benchReport(const char* name, uint64_t iters, uint64_t totalCycles, uint64_t bytesPerOp, int rc);

/// @brief Write exactly `len` bytes to `fd`, retrying on partial writes or `EINTR`.
/// @param fd Target open file descriptor.
/// @param buf Source byte buffer.
/// @param len Exact byte count to write.
/// @return Zero on success, or `-1` on error.
int writeAll(int fd, const void* buf, size_t len);

/// @brief Read exactly `len` bytes from `fd`, retrying on partial reads or `EINTR`.
/// @param fd Source open file descriptor.
/// @param buf Destination byte buffer.
/// @param len Exact byte count to read.
/// @return Zero on success, or `-1` on EOF or error.
int readAll(int fd, void* buf, size_t len);

/// @brief Execute the optional assurance microbenchmarks and emit live telemetry.
void runAssuranceBenchmarks(void);
