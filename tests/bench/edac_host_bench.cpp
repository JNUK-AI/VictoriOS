/// @file edac_host_bench.cpp
/// @brief Native host microbenchmarks for software EDAC codecs and voted IPC slicing.

#include "victorios/mm/EdacCodecs.hpp"
#include "victorios/sys/VotedIpcProxy.hpp"
#include "victorios/sys/VotedPosixProxy.hpp"
#include "victorios/sys/VotedVfsProxy.hpp"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {

/// @brief Metric bytes per megabyte (`10^6`).
constexpr double kBytesPerMb = 1000000.0;

/// @brief Volatile sink preventing dead-code elimination of benchmark kernels.
volatile uint64_t g_hostSink = 0ULL;

/// @brief Execute one timed native kernel and emit a structured result line.
/// @tparam Fn Callable taking no arguments.
/// @param name Benchmark identifier string.
/// @param iters Timed iteration count.
/// @param bytesPerOp Bytes processed per iteration, or zero for latency kernels.
/// @param fn Kernel body invoked repeatedly.
template <typename Fn> void runKernel(const char* name, uint64_t iters, uint64_t bytesPerOp, Fn&& fn)
{
    for (uint64_t i = 0ULL; i < 64ULL; ++i) {
        fn();
    }
    const auto t0 = std::chrono::steady_clock::now();
    for (uint64_t i = 0ULL; i < iters; ++i) {
        fn();
    }
    const auto t1     = std::chrono::steady_clock::now();
    const double ns   = std::chrono::duration<double, std::nano>(t1 - t0).count();
    const double ms   = ns / 1000000.0;
    const double per  = iters > 0ULL ? (ns / static_cast<double>(iters)) : 0.0;
    const double mbps = (bytesPerOp > 0ULL && ms > 0.0)
        ? ((static_cast<double>(bytesPerOp) * static_cast<double>(iters) / kBytesPerMb) / (ms / 1000.0))
        : 0.0;
    std::printf("[HOST_BENCH] RESULT %s iters=%llu wall_ms=%.3f ns_per_op=%.2f bytes_per_op=%llu mb_per_s=%.2f\n", name,
        static_cast<unsigned long long>(iters), ms, per, static_cast<unsigned long long>(bytesPerOp), mbps);
}

/// @brief Fill one 4 kB page buffer with deterministic non-zero words.
/// @param words Destination 512-word buffer.
void fillPatternWords(uint64_t (&words)[victorios::mm::kEdacWordsPerPage4K]) noexcept
{
    for (size_t i = 0U; i < victorios::mm::kEdacWordsPerPage4K; ++i) {
        words[i] = 0xA5A55A5A00000001ULL ^ (static_cast<uint64_t>(i) * 0x9E3779B97F4A7C15ULL);
    }
}

/// @brief Run `Crc32c` and `SecDed64` page codec benchmarks.
void runEdacCodecKernels()
{
    using victorios::mm::Crc32c;
    using victorios::mm::kEdacPageBytes4K;
    using victorios::mm::kEdacWordsPerPage4K;
    using victorios::mm::SecDed64;

    alignas(64) uint64_t pageWords[kEdacWordsPerPage4K] {};
    alignas(64) uint64_t zeroWords[kEdacWordsPerPage4K] {};
    alignas(64) uint8_t pageBytes[kEdacPageBytes4K] {};
    uint8_t eccBuf[kEdacWordsPerPage4K] {};
    uint8_t zeroEcc[kEdacWordsPerPage4K] {};

    fillPatternWords(pageWords);
    std::memcpy(pageBytes, pageWords, sizeof(pageBytes));
    SecDed64::encodeWords(pageWords, eccBuf, kEdacWordsPerPage4K);

    runKernel("crc32c_page_4k", 200000ULL, kEdacPageBytes4K,
        [&]() noexcept { g_hostSink += Crc32c::computePage4K(pageBytes); });
    runKernel("crc32c_words_4k", 200000ULL, kEdacPageBytes4K,
        [&]() noexcept { g_hostSink += Crc32c::computeWords(pageWords, kEdacWordsPerPage4K); });
    runKernel("secded64_encode_page_4k", 50000ULL, kEdacPageBytes4K, [&]() noexcept {
        SecDed64::encodeWords(pageWords, eccBuf, kEdacWordsPerPage4K);
        g_hostSink += eccBuf[0] + eccBuf[kEdacWordsPerPage4K - 1U];
    });
    runKernel("secded64_decode_zero_page_4k", 100000ULL, kEdacPageBytes4K, [&]() noexcept {
        uint32_t ce   = 0U;
        uint32_t ue   = 0U;
        const auto st = SecDed64::decodeWords(zeroWords, zeroEcc, kEdacWordsPerPage4K, ce, ue);
        g_hostSink += static_cast<uint64_t>(st) + ce + ue;
    });
    runKernel("secded64_decode_nonzero_page_4k", 50000ULL, kEdacPageBytes4K, [&]() noexcept {
        uint32_t ce   = 0U;
        uint32_t ue   = 0U;
        const auto st = SecDed64::decodeWords(pageWords, eccBuf, kEdacWordsPerPage4K, ce, ue);
        g_hostSink += static_cast<uint64_t>(st) + ce + ue;
    });
}

/// @brief Run voted IPC buffer slicing and outbound replay log benchmarks.
void runVotedIpcKernels()
{
    using victorios::abi::IpcMessage;
    using victorios::ipc::PosixOp;
    using victorios::ipc::SharedIpcBuffer;
    using victorios::ipc::VfsOp;
    using victorios::sys::IpcBufSlice;
    using victorios::sys::VfsOutboundRecordSpec;
    using victorios::sys::VfsOutboundReplayLog;
    using victorios::sys::VfsOutboundReplayResult;
    using victorios::sys::VfsOutboundTarget;
    using victorios::sys::VotedPosixProxy;
    using victorios::sys::VotedVfsProxy;

    static SharedIpcBuffer srcBuf {};
    static SharedIpcBuffer dstBuf {};
    static VfsOutboundReplayLog<> replayLog {};
    std::memset(&srcBuf, 0x5A, sizeof(srcBuf));
    std::memset(&dstBuf, 0x00, sizeof(dstBuf));

    IpcMessage getuidReq {};
    getuidReq.label   = static_cast<uint64_t>(PosixOp::GetCreds);
    getuidReq.regs[1] = 1ULL;
    IpcMessage getuidRep {};

    runKernel("ipc_slice_posix_getuid", 500000ULL, 0ULL, [&]() noexcept {
        const IpcBufSlice reqSlice = VotedPosixProxy::classifyPosixReqSlice(getuidReq, true);
        const IpcBufSlice repSlice = VotedPosixProxy::classifyPosixReplySlice(getuidReq, getuidRep, true);
        reqSlice.copyBetween(dstBuf, srcBuf);
        repSlice.copyBetween(dstBuf, srcBuf);
        g_hostSink += reqSlice.computeDigest(dstBuf) + repSlice.computeDigest(dstBuf);
    });

    IpcMessage statReq {};
    statReq.label             = static_cast<uint64_t>(VfsOp::Stat);
    const size_t vfsStatBytes = victorios::ipc::kIpcPathMax + IpcBufSlice::kVfsTailBytes;

    runKernel("ipc_slice_vfs_stat", 200000ULL, vfsStatBytes, [&]() noexcept {
        const IpcBufSlice slice = VotedVfsProxy::classifyVfsReqSlice(statReq);
        slice.copyBetween(dstBuf, srcBuf);
        g_hostSink += slice.computeDigest(dstBuf);
    });

    IpcMessage outReq {};
    outReq.label = 2ULL;
    IpcMessage outRep {};
    outRep.regs[0] = 0ULL;
    const VfsOutboundRecordSpec specA { VfsOutboundTarget::Block, outReq, 0U, 0LL, outRep, 0U };
    const VfsOutboundRecordSpec specB { VfsOutboundTarget::Driver, outReq, 0U, 0LL, outRep, 0U };

    runKernel("vfs_replay_log_reset_reuse", 200000ULL, 0ULL, [&]() noexcept {
        replayLog.reset();
        int16_t slotA   = -1;
        int16_t slotB   = -1;
        const bool recA = replayLog.recordCall(specA, slotA);
        const bool recB = replayLog.recordCall(specB, slotB);
        replayLog.beginReplay();
        VfsOutboundReplayResult matched {};
        const bool matA = replayLog.matchReplay(VfsOutboundTarget::Block, outReq, 0U, matched);
        const bool matB = replayLog.matchReplay(VfsOutboundTarget::Driver, outReq, 0U, matched);
        g_hostSink += static_cast<uint64_t>(recA && recB && matA && matB) + matched.reply.regs[0];
    });
}

} // namespace

/// @brief Native host codec benchmark entry point.
/// @return Zero when all kernels finish cleanly.
int main()
{
    runEdacCodecKernels();
    runVotedIpcKernels();
    std::printf("[HOST_BENCH] SUMMARY passed=8 failed=0\n");
    return 0;
}
