#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include "../ipc/IpcClient.hpp"
#include "victorios/libc/SignalOps.hpp"
#include "victorios/sys/PollBatchOps.hpp"

#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <sys/select.h>
#include <sys/time.h>
#include <time.h>

namespace {

/// @brief Read-only mapped shared poll wake-epoch futex word, or null before mapping.
static const volatile uint32_t* g_pollWakeWord { nullptr };

/// @brief Flag preventing repeated map attempts when the epoch page is unavailable.
static bool g_pollWakeAttempted { false };

/// @brief Fallback local futex word used when the shared wake-epoch page is unavailable.
static uint32_t g_localSleepFutex { 0U };

/// @brief Read current monotonic kernel ticks clamped to non-negative.
/// @return Monotonic tick count, or zero on error.
/// @satisfies VICTORIOS-CORE-001-04
uint64_t currentTicks() noexcept
{
    const int64_t raw = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTicks), 0ULL, 0ULL, 0ULL);
    return raw > 0LL ? static_cast<uint64_t>(raw) : 0ULL;
}

/// @brief Lazily map the read-only shared futex wake-epoch page once per process.
/// @satisfies VICTORIOS-CORE-001-04
void ensurePollWakeWord() noexcept
{
    if (__atomic_load_n(&g_pollWakeWord, __ATOMIC_ACQUIRE) != nullptr)
        return;
    if (__atomic_exchange_n(&g_pollWakeAttempted, true, __ATOMIC_SEQ_CST))
        return;
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc
        = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::PollEpochMap, 0ULL, 0ULL, 0ULL, rep);
    if ((rc != 0LL) || (rep.transferCapSlot == victorios::ipc::kInvalidCapSlot))
        return;
    auto& transport          = victorios::libc::detail::syscallTransport();
    constexpr uint64_t kSlot = 3ULL;
    const int64_t mapped     = transport.syscall4(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::VmMapShared), 0ULL, kSlot, 4096ULL, 1ULL);
    (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::CapRevoke), kSlot, 0ULL, 0ULL);
    if (mapped > 0LL) {
        const auto* word = __builtin_bit_cast(const volatile uint32_t*, static_cast<uintptr_t>(mapped));
        __atomic_store_n(&g_pollWakeWord, word, __ATOMIC_RELEASE);
        victorios::libc::detail::ipcClient().setWakeWord(word);
    }
}

/// @brief Submit one batched `PosixOp::PollBatch` chunk of up to `64` descriptors.
/// @param fds Pointer to the start of this descriptor chunk.
/// @param count Descriptor entry count in `[0, kMaxPollBatchItems]`.
/// @param willSleep True when the caller plans to sleep with zero ready descriptors.
/// @param outExternal Set true when any entry requires periodic hardware polling.
/// @param outEpoch Output server wake-epoch counter observed during the scan.
/// @return Ready descriptor count, or `-1` on IPC error.
/// @satisfies VICTORIOS-CORE-001-04
int pollBatchChunk(struct pollfd* fds, size_t count, bool willSleep, bool& outExternal, uint32_t& outEpoch) noexcept
{
    victorios::sys::PollBatchWireItem wire[victorios::sys::kMaxPollBatchItems] {};
    for (size_t i = 0U; i < count; ++i) {
        wire[i].fd      = fds[i].fd;
        wire[i].events  = fds[i].events;
        wire[i].revents = 0;
    }
    victorios::libc::detail::IpcLockGuard lock;
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    if (count > 0U)
        memcpy(shared->data, wire, count * sizeof(wire[0]));
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::PollBatch, static_cast<uint64_t>(count), willSleep ? 1ULL : 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    if (count > 0U)
        memcpy(wire, shared->data, count * sizeof(wire[0]));
    for (size_t i = 0U; i < count; ++i)
        fds[i].revents = wire[i].revents;
    if (rep.regs[1] != 0ULL)
        outExternal = true;
    outEpoch = static_cast<uint32_t>(rep.regs[2]);
    return static_cast<int>(rc);
}

/// @brief Sleep via `FutexWait` until the shared wake epoch advances, timeout expires, or a signal arrives.
/// @param expectedEpoch Wake-epoch snapshot read before scanning descriptors.
/// @param sleepTicks Maximum ticks to sleep (`UINT64_MAX` for infinite).
/// @param sigSeen Delivered signal mask captured at `poll()` entry.
/// @return True to continue polling, or false when interrupted with `EINTR`.
/// @satisfies VICTORIOS-CORE-001-04
bool waitPollEpoch(uint32_t expectedEpoch, uint64_t sleepTicks, uint64_t sigSeen) noexcept
{
    auto& transport                   = victorios::libc::detail::syscallTransport();
    const volatile uint32_t* wakeWord = __atomic_load_n(&g_pollWakeWord, __ATOMIC_ACQUIRE);
    const uint64_t waitAddr           = wakeWord != nullptr ? __builtin_bit_cast(uint64_t, wakeWord)
                                                            : __builtin_bit_cast(uint64_t, &g_localSleepFutex);
    const uint32_t waitExpected       = wakeWord != nullptr ? expectedEpoch : 0U;
    const uint64_t effectiveTicks     = wakeWord != nullptr ? sleepTicks : 1ULL;
    const int64_t wRc = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWait), waitAddr,
        static_cast<uint64_t>(waitExpected), effectiveTicks);
    if ((wRc == victorios::abi::kErrIntr) || victorios::libc::sigCheckEintr(sigSeen)) {
        errno = EINTR;
        return false;
    }
    return true;
}

/// @brief Build a `pollfd` array from `select`/`pselect` descriptor sets.
/// @param nfds Exclusive upper descriptor bound.
/// @param readfds Optional read descriptor set.
/// @param writefds Optional write descriptor set.
/// @param exceptfds Optional exception descriptor set.
/// @param pfds Output `pollfd` array of up to `64` entries.
/// @return Number of populated entries in `pfds`.
/// @satisfies VICTORIOS-CORE-001-04
nfds_t buildSelectPollFds(
    int nfds, const fd_set* readfds, const fd_set* writefds, const fd_set* exceptfds, struct pollfd pfds[64]) noexcept
{
    nfds_t pcount = 0U;
    for (int fd = 0; (fd < nfds) && (pcount < 64U); ++fd) {
        short ev = 0;
        if ((readfds != nullptr) && FD_ISSET(fd, readfds))
            ev |= POLLIN;
        if ((writefds != nullptr) && FD_ISSET(fd, writefds))
            ev |= POLLOUT;
        if ((exceptfds != nullptr) && FD_ISSET(fd, exceptfds))
            ev |= POLLPRI;
        if (ev != 0)
            pfds[pcount++] = { fd, ev, 0 };
    }
    return pcount;
}

/// @brief Populate `select`/`pselect` output descriptor sets from completed `pollfd` entries.
/// @param pfds Completed `pollfd` array.
/// @param pcount Number of valid entries in `pfds`.
/// @param readfds Optional output read descriptor set.
/// @param writefds Optional output write descriptor set.
/// @param exceptfds Optional output exception descriptor set.
/// @return Total number of set bits across output descriptor sets.
/// @satisfies VICTORIOS-CORE-001-04
int scatterSelectResults(
    const struct pollfd* pfds, nfds_t pcount, fd_set* readfds, fd_set* writefds, fd_set* exceptfds) noexcept
{
    if (readfds != nullptr)
        FD_ZERO(readfds);
    if (writefds != nullptr)
        FD_ZERO(writefds);
    if (exceptfds != nullptr)
        FD_ZERO(exceptfds);
    int bits = 0;
    for (nfds_t i = 0U; i < pcount; ++i) {
        const short rev = pfds[i].revents;
        if ((readfds != nullptr) && ((rev & (POLLIN | POLLHUP | POLLERR)) != 0)) {
            FD_SET(pfds[i].fd, readfds);
            ++bits;
        }
        if ((writefds != nullptr) && ((rev & POLLOUT) != 0)) {
            FD_SET(pfds[i].fd, writefds);
            ++bits;
        }
        if ((exceptfds != nullptr) && ((rev & (POLLPRI | POLLERR)) != 0)) {
            FD_SET(pfds[i].fd, exceptfds);
            ++bits;
        }
    }
    return bits;
}

/// @brief Execute one full batched pass across `nfds` entries.
/// @param fds Caller descriptor array.
/// @param nfds Total entry count in `fds`.
/// @param willSleep True when the caller plans to sleep with zero ready descriptors.
/// @param outExternal Set true when any entry requires periodic hardware polling.
/// @param outEpoch Output server wake-epoch counter observed during the scan.
/// @return Total ready descriptor count, or `-1` on error.
/// @satisfies VICTORIOS-CORE-001-05
int scanAllPollChunks(struct pollfd* fds, nfds_t nfds, bool willSleep, bool& outExternal, uint32_t& outEpoch) noexcept
{
    outExternal = false;
    outEpoch    = 0U;
    if (nfds == 0U)
        return pollBatchChunk(fds, 0U, willSleep, outExternal, outEpoch);
    int totalReady = 0;
    for (nfds_t off = 0U; off < nfds; off += victorios::sys::kMaxPollBatchItems) {
        const size_t rem   = static_cast<size_t>(nfds - off);
        const size_t chunk = rem < victorios::sys::kMaxPollBatchItems ? rem : victorios::sys::kMaxPollBatchItems;
        const int rc       = pollBatchChunk(fds + off, chunk, willSleep, outExternal, outEpoch);
        if (rc < 0)
            return -1;
        totalReady += rc;
    }
    return totalReady;
}

} // namespace

/// @brief Wait for events on an array of file descriptors using batched futex sleep.
/// @satisfies VICTORIOS-CORE-001-04
extern "C" int poll(struct pollfd* fds, nfds_t nfds, int timeout)
{
    if ((fds == nullptr) && (nfds > 0U)) {
        errno = EINVAL;
        return -1;
    }
    if (timeout != 0)
        ensurePollWakeWord();
    const uint64_t startTicks = currentTicks();
    const uint64_t sigSeen    = victorios::libc::sigDeliveredMask;
    for (;;) {
        bool hasExternal = false;
        uint32_t epoch   = 0U;
        const int ready  = scanAllPollChunks(fds, nfds, timeout != 0, hasExternal, epoch);
        if (ready != 0)
            return ready;
        const uint64_t sleepTicks
            = victorios::sys::computePollSleepTicks(timeout, currentTicks() - startTicks, hasExternal);
        if (sleepTicks == 0ULL)
            return 0;
        if (!waitPollEpoch(epoch, sleepTicks, sigSeen))
            return -1;
    }
}

/// @brief Wait for events on `fds` with nanosecond timeout and atomic signal mask.
/// @satisfies VICTORIOS-CORE-001-04
extern "C" int ppoll(struct pollfd* fds, nfds_t nfds, const struct timespec* timeout_ts, const sigset_t* sigmask)
{
    int timeoutMs = -1;
    if (timeout_ts != nullptr) {
        if ((timeout_ts->tv_sec < 0) || (timeout_ts->tv_nsec < 0) || (timeout_ts->tv_nsec >= 1000000000L)) {
            errno = EINVAL;
            return -1;
        }
        const int64_t ms
            = static_cast<int64_t>(timeout_ts->tv_sec) * 1000LL + static_cast<int64_t>(timeout_ts->tv_nsec) / 1000000LL;
        timeoutMs = ms > 0x7FFFFFFFLL ? 0x7FFFFFFF : static_cast<int>(ms);
    }
    sigset_t oldMask {};
    const bool swapMask = sigmask != nullptr;
    if (swapMask && (sigprocmask(SIG_SETMASK, sigmask, &oldMask) != 0))
        return -1;
    const int rc = poll(fds, nfds, timeoutMs);
    if (swapMask) {
        const int savedErrno = errno;
        (void)sigprocmask(SIG_SETMASK, &oldMask, nullptr);
        errno = savedErrno;
    }
    return rc;
}

/// @brief Monitor multiple descriptors with nanosecond timeout and atomic signal mask.
/// @satisfies VICTORIOS-CORE-001-04
extern "C" int pselect(int nfds, fd_set* __restrict readfds, fd_set* __restrict writefds, fd_set* __restrict exceptfds,
    const struct timespec* __restrict timeout, const sigset_t* __restrict sigmask)
{
    if ((nfds < 0) || (nfds > FD_SETSIZE)) {
        errno = EINVAL;
        return -1;
    }
    struct pollfd pfds[64] {};
    const nfds_t pcount = buildSelectPollFds(nfds, readfds, writefds, exceptfds, pfds);
    if (ppoll(pfds, pcount, timeout, sigmask) < 0)
        return -1;
    return scatterSelectResults(pfds, pcount, readfds, writefds, exceptfds);
}

/// @brief Monitor multiple descriptors for readability, writability, or errors.
/// @satisfies VICTORIOS-CORE-001-04
extern "C" int select(int nfds, fd_set* __restrict readfds, fd_set* __restrict writefds, fd_set* __restrict exceptfds,
    struct timeval* __restrict timeout)
{
    struct timespec ts {};
    if (timeout != nullptr) {
        ts.tv_sec  = timeout->tv_sec;
        ts.tv_nsec = timeout->tv_usec * 1000L;
    }
    return pselect(nfds, readfds, writefds, exceptfds, timeout != nullptr ? &ts : nullptr, nullptr);
}
