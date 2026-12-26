#include "../ipc/IpcClient.hpp"

#include <aio.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

namespace {

/// @brief Maximum tracked in-flight and queued asynchronous operations.
constexpr size_t kMaxAioActive = 256U;

/// @brief First-in, first-out queue entry for one asynchronous I/O operation.
/// @satisfies POSIX-2024-SYNC-001-03
struct AioQueueEntry {
    /// @brief Control block pointer.
    struct aiocb* cb { nullptr };
    /// @brief File descriptor the operation targets.
    int fildes { -1 };
    /// @brief Operation mode (`LIO_READ`, `LIO_WRITE`, or `LIO_NOP` for sync).
    int op { LIO_NOP };
    /// @brief True once a worker thread has started executing this entry.
    bool inFlight { false };
};

/// @brief Global first-in, first-out operation queue guarded by `g_aioMutex`.
AioQueueEntry g_aioQueue[kMaxAioActive] {};
/// @brief Number of valid entries in `g_aioQueue`.
size_t g_aioCount = 0U;
/// @brief File descriptors that currently have an active worker thread.
int g_aioWorkerFds[kMaxAioActive] {};
/// @brief Number of active descriptors in `g_aioWorkerFds`.
size_t g_aioWorkerCount = 0U;
/// @brief Mutex guarding `g_aioQueue` and `g_aioWorkerFds`.
pthread_mutex_t g_aioMutex = PTHREAD_MUTEX_INITIALIZER;

/// @brief Remove one entry at `index` from `g_aioQueue` (caller holds `g_aioMutex`).
/// @param index Queue index to remove.
/// @satisfies POSIX-2024-SYNC-001-03
void removeAioAtLocked(size_t index) noexcept
{
    for (size_t i = index; i + 1U < g_aioCount; ++i)
        g_aioQueue[i] = g_aioQueue[i + 1U];
    if (g_aioCount > 0U)
        g_aioQueue[--g_aioCount] = AioQueueEntry {};
}

/// @brief Remove descriptor `fd` from `g_aioWorkerFds` (caller holds `g_aioMutex`).
/// @param fd File descriptor whose worker is exiting.
/// @satisfies POSIX-2024-SYNC-001-03
void removeWorkerFdLocked(int fd) noexcept
{
    for (size_t i = 0U; i < g_aioWorkerCount; ++i) {
        if (g_aioWorkerFds[i] == fd) {
            g_aioWorkerFds[i]                = g_aioWorkerFds[--g_aioWorkerCount];
            g_aioWorkerFds[g_aioWorkerCount] = -1;
            break;
        }
    }
}

/// @brief Execute one read or write transfer for an asynchronous I/O control block.
/// @param cb Target control block.
/// @param op Operation opcode (`LIO_READ` or `LIO_WRITE`).
/// @param err Output errno value on failure.
/// @return Transferred byte count, or `-1` on error.
/// @satisfies POSIX-2024-SYNC-001-03
ssize_t executeAioReadWrite(struct aiocb* cb, int op, int& err) noexcept
{
    // misra-cpp23-exempt: MISRA-M23-003 (std-byteswap-unreachable) - POSIX C ABI
    char* buf        = const_cast<char*>(static_cast<const volatile char*>(cb->aio_buf));
    size_t remaining = cb->aio_nbytes;
    off_t off        = cb->aio_offset;
    bool positional  = (off < 0);
    if (!positional) {
        errno = 0;
        if (lseek(cb->aio_fildes, 0, SEEK_CUR) == static_cast<off_t>(-1) && errno == ESPIPE)
            positional = true;
    }
    ssize_t total = 0;
    while (remaining > 0U) {
        ssize_t r = op == LIO_READ
            ? (positional ? read(cb->aio_fildes, buf, remaining) : pread(cb->aio_fildes, buf, remaining, off))
            : (positional ? write(cb->aio_fildes, buf, remaining) : pwrite(cb->aio_fildes, buf, remaining, off));
        if (r < 0) {
            if (errno == EINTR)
                continue;
            err = errno;
            return -1;
        }
        if (r == 0)
            break;
        buf += r;
        remaining -= static_cast<size_t>(r);
        if (!positional)
            off += r;
        total += r;
    }
    return total;
}

/// @brief Pop the next pending request for `fd` or remove the worker when none remain.
/// @param fd File descriptor owned by this worker.
/// @param op Output operation opcode.
/// @return Control block pointer, or `nullptr` when queue is drained.
/// @satisfies POSIX-2024-SYNC-001-03
struct aiocb* dequeueAioForFd(int fd, int& op) noexcept
{
    (void)pthread_mutex_lock(&g_aioMutex);
    for (size_t i = 0U; i < g_aioCount; ++i) {
        if (g_aioQueue[i].fildes == fd && !g_aioQueue[i].inFlight) {
            g_aioQueue[i].inFlight = true;
            op                     = g_aioQueue[i].op;
            struct aiocb* cb       = g_aioQueue[i].cb;
            (void)pthread_mutex_unlock(&g_aioMutex);
            return cb;
        }
    }
    removeWorkerFdLocked(fd);
    (void)pthread_mutex_unlock(&g_aioMutex);
    return nullptr;
}

/// @brief Mark `cb` complete, dequeue it, notify its signal event, and wake waiters.
/// @param cb Completed control block.
/// @param res Transfer result value.
/// @param err Completion errno value.
/// @satisfies POSIX-2024-SYNC-001-03
void finishAioEntry(struct aiocb* cb, ssize_t res, int err) noexcept
{
    if (__atomic_load_n(&cb->__cancelled, __ATOMIC_ACQUIRE) == 0) {
        cb->__return_value = res;
        __atomic_store_n(&cb->__error_code, err, __ATOMIC_RELEASE);
    }
    __atomic_store_n(&cb->__done, 1, __ATOMIC_RELEASE);
    (void)pthread_mutex_lock(&g_aioMutex);
    for (size_t i = 0U; i < g_aioCount; ++i) {
        if (g_aioQueue[i].cb == cb) {
            removeAioAtLocked(i);
            break;
        }
    }
    (void)pthread_mutex_unlock(&g_aioMutex);
    if (__atomic_load_n(&cb->__cancelled, __ATOMIC_ACQUIRE) == 0 && cb->aio_sigevent.sigev_notify == SIGEV_SIGNAL
        && cb->aio_sigevent.sigev_signo > 0) {
        (void)sigqueue(getpid(), cb->aio_sigevent.sigev_signo, cb->aio_sigevent.sigev_value);
    }
    (void)victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWake), __builtin_bit_cast(uint64_t, &cb->__done),
        0x7FFFFFFFULL, 0ULL);
}

/// @brief Drain queued asynchronous I/O requests for one file descriptor in order.
/// @param rawArg Heap-allocated file descriptor pointer.
/// @return Always `nullptr`.
/// @satisfies POSIX-2024-SYNC-001-03
void* runAioFdWorker(void* rawArg)
{
    const int fd = *static_cast<int*>(rawArg);
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    free(rawArg);
    for (;;) {
        int op           = LIO_NOP;
        struct aiocb* cb = dequeueAioForFd(fd, op);
        if (cb == nullptr)
            return nullptr;
        int err     = 0;
        ssize_t res = -1;
        if (op == LIO_READ || op == LIO_WRITE) {
            res = executeAioReadWrite(cb, op, err);
        } else {
            res = fsync(cb->aio_fildes);
            err = res < 0 ? errno : 0;
        }
        finishAioEntry(cb, res, err);
    }
}

/// @brief Validate parameters for an AIO read or write request.
/// @param cb Non-null control block.
/// @return Zero on valid input, or `-1` with `errno` set.
/// @satisfies POSIX-2024-SYNC-001-03
int validateAioRwFields(const struct aiocb* cb) noexcept
{
    if (cb->aio_reqprio < 0) {
        errno = EINVAL;
        return -1;
    }
    if (cb->aio_nbytes > 0U && cb->aio_buf == nullptr) {
        errno = EFAULT;
        return -1;
    }
    if (cb->aio_offset < 0) {
        errno = 0;
        if (lseek(cb->aio_fildes, 0, SEEK_CUR) != static_cast<off_t>(-1) || errno != ESPIPE) {
            errno = EINVAL;
            return -1;
        }
    }
    return 0;
}

/// @brief Validate parameters of an `aiocb` submission before queueing.
/// @param cb Target control block.
/// @param op Operation opcode.
/// @return Zero on valid input, or `-1` with `errno` set.
/// @satisfies POSIX-2024-SYNC-001-03
int validateAioRequest(struct aiocb* cb, int op) noexcept
{
    if (cb == nullptr || (op != LIO_READ && op != LIO_WRITE && op != LIO_NOP)) {
        errno = EINVAL;
        return -1;
    }
    if (op == LIO_NOP) {
        if (cb->aio_fildes < 0) {
            errno = EBADF;
            return -1;
        }
        return fcntl(cb->aio_fildes, F_GETFD) == -1 ? -1 : 0;
    }
    return validateAioRwFields(cb);
}

/// @brief Roll back a queued AIO entry and worker registration after thread-spawn failure.
/// @param cb Failed control block.
/// @param errCode Error code to record.
/// @satisfies POSIX-2024-SYNC-001-03
void rollbackAioSubmission(struct aiocb* cb, int errCode) noexcept
{
    (void)pthread_mutex_lock(&g_aioMutex);
    removeWorkerFdLocked(cb->aio_fildes);
    for (size_t i = 0U; i < g_aioCount; ++i) {
        if (g_aioQueue[i].cb == cb) {
            removeAioAtLocked(i);
            break;
        }
    }
    (void)pthread_mutex_unlock(&g_aioMutex);
    __atomic_store_n(&cb->__error_code, errCode, __ATOMIC_RELEASE);
    __atomic_store_n(&cb->__done, 1, __ATOMIC_RELEASE);
    errno = errCode;
}

/// @brief Spawn a detached worker thread for `cb->aio_fildes`.
/// @param cb Triggering control block.
/// @return Zero on success, or `-1` with rollback applied.
/// @satisfies POSIX-2024-SYNC-001-08
int spawnAioWorker(struct aiocb* cb) noexcept
{
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    int* fdArg = static_cast<int*>(malloc(sizeof(int)));
    if (fdArg == nullptr) {
        rollbackAioSubmission(cb, EAGAIN);
        return -1;
    }
    *fdArg = cb->aio_fildes;
    pthread_attr_t attr {};
    (void)pthread_attr_init(&attr);
    (void)pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_t th = 0U;
    const int rc = pthread_create(&th, &attr, runAioFdWorker, fdArg);
    (void)pthread_attr_destroy(&attr);
    if (rc != 0) {
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        free(fdArg);
        rollbackAioSubmission(cb, rc);
        return -1;
    }
    return 0;
}

/// @brief Spawn a detached worker thread to execute `op` for `cb`.
/// @param cb Target asynchronous I/O control block.
/// @param op Operation opcode (`LIO_READ`, `LIO_WRITE`, or `LIO_NOP`).
/// @return Zero on queue success, or `-1` with `errno` set.
/// @satisfies POSIX-2024-SYNC-001-08
int submitAio(struct aiocb* cb, int op) noexcept
{
    if (validateAioRequest(cb, op) != 0)
        return -1;
    cb->__return_value = -1;
    __atomic_store_n(&cb->__cancelled, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&cb->__collected, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&cb->__error_code, EINPROGRESS, __ATOMIC_RELEASE);
    __atomic_store_n(&cb->__done, 0, __ATOMIC_RELEASE);

    bool needWorker = false;
    (void)pthread_mutex_lock(&g_aioMutex);
    if (g_aioCount >= kMaxAioActive) {
        (void)pthread_mutex_unlock(&g_aioMutex);
        __atomic_store_n(&cb->__error_code, EAGAIN, __ATOMIC_RELEASE);
        __atomic_store_n(&cb->__done, 1, __ATOMIC_RELEASE);
        errno = EAGAIN;
        return -1;
    }
    g_aioQueue[g_aioCount++] = AioQueueEntry { cb, cb->aio_fildes, op, false };
    bool hasWorker           = false;
    for (size_t i = 0U; i < g_aioWorkerCount; ++i) {
        if (g_aioWorkerFds[i] == cb->aio_fildes) {
            hasWorker = true;
            break;
        }
    }
    if (!hasWorker && g_aioWorkerCount < kMaxAioActive) {
        g_aioWorkerFds[g_aioWorkerCount++] = cb->aio_fildes;
        needWorker                         = true;
    }
    (void)pthread_mutex_unlock(&g_aioMutex);
    return needWorker ? spawnAioWorker(cb) : 0;
}

/// @brief Watcher argument for a `lio_listio` batch completion signal.
/// @satisfies POSIX-2024-SYNC-001-08
struct LioBatch {
    /// @brief Number of control blocks in `list`.
    int nent { 0 };
    /// @brief Heap copy of the control block pointer array.
    struct aiocb** list { nullptr };
    /// @brief Batch completion signal event.
    /// @satisfies POSIX-2024-SYNC-001-08
    struct sigevent sig {};
};

/// @brief Wait for a `lio_listio` batch and raise its `SIGEV_SIGNAL` notification.
/// @param rawArg Heap-allocated `LioBatch` pointer.
/// @return Always `nullptr`.
/// @satisfies POSIX-2024-SYNC-001-08
void* runLioWatcher(void* rawArg)
{
    auto* batch = static_cast<LioBatch*>(rawArg);
    for (int i = 0; i < batch->nent; ++i) {
        if (batch->list[i] == nullptr || batch->list[i]->aio_lio_opcode == LIO_NOP)
            continue;
        const struct aiocb* one[1] = { batch->list[i] };
        (void)aio_suspend(one, 1, nullptr);
    }
    if (batch->sig.sigev_notify == SIGEV_SIGNAL && batch->sig.sigev_signo > 0)
        (void)sigqueue(getpid(), batch->sig.sigev_signo, batch->sig.sigev_value);
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    free(batch->list);
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    free(batch);
    return nullptr;
}

/// @brief Convert an optional relative `timespec` timeout into kernel ticks.
/// @param timeout Optional relative timeout pointer.
/// @param hasTimeout Output flag set to true when `timeout != nullptr`.
/// @param ticksLeft Output tick budget.
/// @return True when valid, or false on invalid `timespec`.
/// @satisfies POSIX-2024-SYNC-001-08
bool parseAioTimeout(const struct timespec* timeout, bool& hasTimeout, uint64_t& ticksLeft) noexcept
{
    hasTimeout = false;
    ticksLeft  = 0ULL;
    if (timeout == nullptr)
        return true;
    if (timeout->tv_sec < 0 || timeout->tv_nsec < 0 || timeout->tv_nsec >= 1000000000L)
        return false;
    hasTimeout              = true;
    const int64_t ns        = static_cast<int64_t>(timeout->tv_sec) * 1000000000LL + timeout->tv_nsec;
    const int64_t nsPerTick = static_cast<int64_t>(victorios::abi::kNsPerTick);
    ticksLeft               = ns > 0LL ? static_cast<uint64_t>((ns + nsPerTick - 1LL) / nsPerTick) : 0ULL;
    return true;
}

/// @brief Scan `list` for any completed or first pending AIO entry.
/// @param list Array of `aiocb` pointers.
/// @param nent Entry count.
/// @param firstPending Output first incomplete control block.
/// @return True when at least one entry is already done.
/// @satisfies POSIX-2024-SYNC-001-08
bool scanAioSuspendList(const struct aiocb* const list[], int nent, const struct aiocb*& firstPending) noexcept
{
    firstPending = nullptr;
    for (int i = 0; i < nent; ++i) {
        if (list[i] == nullptr)
            continue;
        if (__atomic_load_n(&list[i]->__done, __ATOMIC_ACQUIRE) != 0)
            return true;
        if (firstPending == nullptr)
            firstPending = list[i];
    }
    return false;
}

/// @brief Check whether a queued AIO entry matches an `aio_cancel` target.
/// @param entry Queue entry to inspect.
/// @param fildes Target descriptor or `-1`.
/// @param aiocbp Specific control block or `nullptr`.
/// @return True when the entry requires cancellation.
/// @satisfies POSIX-2024-SYNC-001-08
bool matchesCancelTarget(const AioQueueEntry& entry, int fildes, const struct aiocb* aiocbp) noexcept
{
    if (aiocbp != nullptr)
        return entry.cb == aiocbp && (fildes == -1 || entry.fildes == fildes);
    return fildes == -1 || entry.fildes == fildes;
}

/// @brief Mark a queued AIO entry cancelled, wake waiters, and raise its signal.
/// @param cb Target control block.
/// @satisfies POSIX-2024-SYNC-001-08
void markAioCancelled(struct aiocb* cb) noexcept
{
    __atomic_store_n(&cb->__cancelled, 1, __ATOMIC_RELEASE);
    __atomic_store_n(&cb->__error_code, ECANCELED, __ATOMIC_RELEASE);
    cb->__return_value = -1;
    __atomic_store_n(&cb->__done, 1, __ATOMIC_RELEASE);
    (void)victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWake), __builtin_bit_cast(uint64_t, &cb->__done),
        0x7FFFFFFFULL, 0ULL);
    if (cb->aio_sigevent.sigev_notify == SIGEV_SIGNAL && cb->aio_sigevent.sigev_signo > 0)
        (void)sigqueue(getpid(), cb->aio_sigevent.sigev_signo, cb->aio_sigevent.sigev_value);
}

/// @brief Spawn a detached watcher thread for `LIO_NOWAIT` batch completion signal.
/// @param list Control block array.
/// @param nent Entry count.
/// @param sig Batch signal event.
/// @return Zero on success, or `-1` with `errno` set.
/// @satisfies POSIX-2024-SYNC-001-08
int spawnLioWatcher(struct aiocb* const __restrict list[], int nent, const struct sigevent* sig) noexcept
{
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    auto* batch = static_cast<LioBatch*>(malloc(sizeof(LioBatch)));
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    auto** copy = static_cast<struct aiocb**>(malloc(static_cast<size_t>(nent) * sizeof(void*)));
    if (batch == nullptr || copy == nullptr) {
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        free(batch);
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        free(copy);
        errno = EAGAIN;
        return -1;
    }
    for (int i = 0; i < nent; ++i)
        copy[i] = list[i];
    batch->nent = nent;
    batch->list = copy;
    batch->sig  = *sig;
    pthread_attr_t attr {};
    (void)pthread_attr_init(&attr);
    (void)pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_t th = 0U;
    const int rc = pthread_create(&th, &attr, runLioWatcher, batch);
    (void)pthread_attr_destroy(&attr);
    if (rc != 0) {
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        free(copy);
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        free(batch);
        errno = rc;
        return -1;
    }
    return 0;
}

/// @brief Wait for all in-progress entries in a `LIO_WAIT` batch.
/// @param list Control block array.
/// @param nent Entry count.
/// @return True when any wait failed.
/// @satisfies POSIX-2024-SYNC-001-09
bool waitLioBatch(struct aiocb* const __restrict list[], int nent) noexcept
{
    bool anyFailed = false;
    for (int i = 0; i < nent; ++i) {
        if (list[i] == nullptr)
            continue;
        const int opcode = list[i]->aio_lio_opcode;
        if ((opcode == LIO_READ || opcode == LIO_WRITE)
            && __atomic_load_n(&list[i]->__error_code, __ATOMIC_ACQUIRE) == EINPROGRESS) {
            const struct aiocb* one[1] = { list[i] };
            if (aio_suspend(one, 1, nullptr) != 0)
                anyFailed = true;
        }
    }
    return anyFailed;
}

/// @brief Submit every non-null, non-`LIO_NOP` entry in a `lio_listio` array.
/// @param list Control block array.
/// @param nent Entry count.
/// @return True when any submission failed.
/// @satisfies POSIX-2024-SYNC-001-09
bool submitLioBatch(struct aiocb* const __restrict list[], int nent) noexcept
{
    bool anyFailed = false;
    for (int i = 0; i < nent; ++i) {
        if (list[i] == nullptr || list[i]->aio_lio_opcode == LIO_NOP)
            continue;
        const int opcode = list[i]->aio_lio_opcode;
        if (opcode != LIO_READ && opcode != LIO_WRITE) {
            list[i]->__error_code = EINVAL;
            list[i]->__done       = 1;
            anyFailed             = true;
            continue;
        }
        if (submitAio(list[i], opcode) != 0)
            anyFailed = true;
    }
    return anyFailed;
}

/// @brief Cancel matching entries in `g_aioQueue` under `g_aioMutex`.
/// @param fildes Target descriptor or `-1`.
/// @param aiocbp Specific control block or `nullptr`.
/// @param canceled Output count of cancelled entries.
/// @param notCanceled Output count of in-flight matching entries.
/// @satisfies POSIX-2024-SYNC-001-09
void cancelQueuedAioLocked(int fildes, struct aiocb* aiocbp, int& canceled, int& notCanceled) noexcept
{
    size_t i = 0U;
    while (i < g_aioCount) {
        AioQueueEntry& entry = g_aioQueue[i];
        if (!matchesCancelTarget(entry, fildes, aiocbp)) {
            ++i;
            continue;
        }
        if (entry.inFlight) {
            ++notCanceled;
            ++i;
            continue;
        }
        struct aiocb* cb = entry.cb;
        removeAioAtLocked(i);
        markAioCancelled(cb);
        ++canceled;
    }
}

} // namespace

extern "C" {

/// @brief Queue an asynchronous read operation for `aiocbp`.
/// @param aiocbp Asynchronous I/O control block pointer.
/// @return Zero on queue success, or `-1` on error.
/// @satisfies POSIX-2024-SYNC-001-09
int aio_read(struct aiocb* aiocbp)
{
    return submitAio(aiocbp, LIO_READ);
}

/// @brief Queue an asynchronous write operation for `aiocbp`.
/// @param aiocbp Asynchronous I/O control block pointer.
/// @return Zero on queue success, or `-1` on error.
/// @satisfies POSIX-2024-SYNC-001-09
int aio_write(struct aiocb* aiocbp)
{
    return submitAio(aiocbp, LIO_WRITE);
}

/// @brief Query completion error status of `aiocbp`.
/// @param aiocbp Asynchronous I/O control block pointer.
/// @return Zero on success, `EINPROGRESS` while pending, or positive `errno`.
/// @satisfies POSIX-2024-SYNC-001-09
int aio_error(const struct aiocb* aiocbp)
{
    if (aiocbp == nullptr)
        return EINVAL;
    const int err  = __atomic_load_n(&aiocbp->__error_code, __ATOMIC_ACQUIRE);
    const int done = __atomic_load_n(&aiocbp->__done, __ATOMIC_ACQUIRE);
    // A zeroed block that was never submitted does not refer to an operation.
    if (err == 0 && done == 0)
        return EINVAL;
    return err;
}

/// @brief Collect return value of completed asynchronous operation `aiocbp`.
/// @param aiocbp Asynchronous I/O control block pointer.
/// @return Byte count on success, or `-1` on error.
/// @satisfies POSIX-2024-SYNC-001-09
ssize_t aio_return(struct aiocb* aiocbp)
{
    if (aiocbp == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (__atomic_load_n(&aiocbp->__collected, __ATOMIC_ACQUIRE) != 0) {
        errno = EINVAL;
        return -1;
    }
    const int err  = __atomic_load_n(&aiocbp->__error_code, __ATOMIC_ACQUIRE);
    const int done = __atomic_load_n(&aiocbp->__done, __ATOMIC_ACQUIRE);
    if (err == 0 && done == 0) {
        // Never submitted: no result to collect.
        errno = EINVAL;
        return -1;
    }
    __atomic_store_n(&aiocbp->__collected, 1, __ATOMIC_RELEASE);
    if (err != 0) {
        errno = err;
        return -1;
    }
    return aiocbp->__return_value;
}

/// @brief Block until at least one entry in `list` finishes or `timeout` expires.
/// @param list Array of `aiocb` pointers.
/// @param nent Number of elements in `list`.
/// @param timeout Optional relative timeout, or `NULL`.
/// @return Zero on completion, or `-1` with `errno = EAGAIN` on timeout.
/// @satisfies POSIX-2024-SYNC-001-09
int aio_suspend(const struct aiocb* const list[], int nent, const struct timespec* timeout)
{
    if (list == nullptr || nent < 0) {
        errno = EINVAL;
        return -1;
    }
    uint64_t ticksLeft = 0ULL;
    bool hasTimeout    = false;
    if (!parseAioTimeout(timeout, hasTimeout, ticksLeft)) {
        errno = EINVAL;
        return -1;
    }
    auto& transport = victorios::libc::detail::syscallTransport();
    for (;;) {
        const struct aiocb* firstPending = nullptr;
        if (scanAioSuspendList(list, nent, firstPending) || firstPending == nullptr)
            return 0;
        if (hasTimeout && ticksLeft == 0ULL) {
            errno = EAGAIN;
            return -1;
        }
        const uint64_t step = hasTimeout ? (ticksLeft > 1ULL ? 1ULL : ticksLeft) : 1ULL;
        (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWait),
            __builtin_bit_cast(uint64_t, &firstPending->__done), 0ULL, step);
        if (hasTimeout)
            ticksLeft -= step;
    }
}

/// @brief Attempt to cancel pending asynchronous operations on `fildes`.
/// @param fildes Target file descriptor.
/// @param aiocbp Specific control block to cancel, or `NULL`.
/// @return `AIO_CANCELED`, `AIO_NOTCANCELED`, `AIO_ALLDONE`, or `-1`.
/// @satisfies POSIX-2024-SYNC-001-09
int aio_cancel(int fildes, struct aiocb* aiocbp)
{
    if (fildes < -1 || (fildes == -1 && aiocbp == nullptr)) {
        errno = EBADF;
        return -1;
    }
    if (aiocbp != nullptr && fildes != -1 && aiocbp->aio_fildes != fildes)
        return (__atomic_load_n(&aiocbp->__done, __ATOMIC_ACQUIRE) != 0) ? AIO_ALLDONE : AIO_NOTCANCELED;
    int canceled    = 0;
    int notCanceled = 0;
    (void)pthread_mutex_lock(&g_aioMutex);
    cancelQueuedAioLocked(fildes, aiocbp, canceled, notCanceled);
    (void)pthread_mutex_unlock(&g_aioMutex);
    if (notCanceled > 0)
        return AIO_NOTCANCELED;
    return canceled > 0 ? AIO_CANCELED : AIO_ALLDONE;
}

/// @brief Queue an asynchronous file synchronisation on `aiocbp->aio_fildes`.
/// @param op Sync mode (`O_SYNC` or `O_DSYNC`).
/// @param aiocbp Asynchronous I/O control block pointer.
/// @return Zero on queue success, or `-1` on error.
/// @satisfies POSIX-2024-SYNC-001-09
int aio_fsync(int op, struct aiocb* aiocbp)
{
    if (op != O_SYNC && op != O_DSYNC) {
        errno = EINVAL;
        return -1;
    }
    return submitAio(aiocbp, LIO_NOP);
}

/// @brief Submit a batch of asynchronous I/O requests.
/// @param mode `LIO_WAIT` or `LIO_NOWAIT`.
/// @param list Array of `aiocb` pointers.
/// @param nent Number of entries in `list`.
/// @param sig Optional batch completion signal event.
/// @return Zero on success, or `-1` on error.
/// @satisfies POSIX-2024-SYNC-001-10
int lio_listio(int mode, struct aiocb* const __restrict list[], int nent, struct sigevent* __restrict sig)
{
    if (list == nullptr || nent < 0 || (mode != LIO_WAIT && mode != LIO_NOWAIT)) {
        errno = EINVAL;
        return -1;
    }
    bool anyFailed = submitLioBatch(list, nent);
    if (mode == LIO_WAIT) {
        if (waitLioBatch(list, nent))
            anyFailed = true;
        if (anyFailed) {
            errno = EIO;
            return -1;
        }
        return 0;
    }
    if (anyFailed) {
        errno = EIO;
        return -1;
    }
    if (sig != nullptr && sig->sigev_notify == SIGEV_SIGNAL)
        return spawnLioWatcher(list, nent, sig);
    return 0;
}

} // extern "C"
