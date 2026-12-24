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
AioQueueEntry g_aioQueue[kMaxAioActive] { };
/// @brief Number of valid entries in `g_aioQueue`.
size_t g_aioCount = 0U;
/// @brief File descriptors that currently have an active worker thread.
int g_aioWorkerFds[kMaxAioActive] { };
/// @brief Number of active descriptors in `g_aioWorkerFds`.
size_t g_aioWorkerCount = 0U;
/// @brief Mutex guarding `g_aioQueue` and `g_aioWorkerFds`.
pthread_mutex_t g_aioMutex = PTHREAD_MUTEX_INITIALIZER;

/// @brief Remove one entry at `index` from `g_aioQueue` (caller holds `g_aioMutex`).
/// @param index Queue index to remove.
void removeAioAtLocked(size_t index) noexcept
{
    for (size_t i = index; i + 1U < g_aioCount; ++i)
        g_aioQueue[i] = g_aioQueue[i + 1U];
    if (g_aioCount > 0U)
        g_aioQueue[--g_aioCount] = AioQueueEntry { };
}

/// @brief Remove descriptor `fd` from `g_aioWorkerFds` (caller holds `g_aioMutex`).
/// @param fd File descriptor whose worker is exiting.
void removeWorkerFdLocked(int fd) noexcept
{
    for (size_t i = 0U; i < g_aioWorkerCount; ++i) {
        if (g_aioWorkerFds[i] == fd) {
            g_aioWorkerFds[i] = g_aioWorkerFds[--g_aioWorkerCount];
            g_aioWorkerFds[g_aioWorkerCount] = -1;
            break;
        }
    }
}

/// @brief Drain queued asynchronous I/O requests for one file descriptor in order.
/// @param rawArg Heap-allocated file descriptor pointer.
/// @return Always `nullptr`.
void* runAioFdWorker(void* rawArg)
{
    const int fd = *static_cast<int*>(rawArg);
    free(rawArg);

    for (;;) {
        struct aiocb* cb = nullptr;
        int op = LIO_NOP;
        (void)pthread_mutex_lock(&g_aioMutex);
        for (size_t i = 0U; i < g_aioCount; ++i) {
            if (g_aioQueue[i].fildes == fd && !g_aioQueue[i].inFlight) {
                g_aioQueue[i].inFlight = true;
                cb = g_aioQueue[i].cb;
                op = g_aioQueue[i].op;
                break;
            }
        }
        if (cb == nullptr) {
            removeWorkerFdLocked(fd);
            (void)pthread_mutex_unlock(&g_aioMutex);
            return nullptr;
        }
        (void)pthread_mutex_unlock(&g_aioMutex);

        ssize_t res = -1;
        int err = 0;
        if (op == LIO_READ || op == LIO_WRITE) {
            // Drive the transfer to completion; pipes and sockets need positional I/O.
            char* buf = const_cast<char*>(static_cast<const volatile char*>(cb->aio_buf));
            size_t remaining = cb->aio_nbytes;
            off_t off = cb->aio_offset;
            bool positional = (off < 0);
            if (!positional) {
                // Probe seekability once: pipes reject pread/pwrite with ESPIPE.
                errno = 0;
                if (lseek(cb->aio_fildes, 0, SEEK_CUR) == static_cast<off_t>(-1) && errno == ESPIPE)
                    positional = true;
            }
            ssize_t total = 0;
            while (remaining > 0U) {
                ssize_t r = -1;
                if (op == LIO_READ)
                    r = positional ? read(cb->aio_fildes, buf, remaining)
                                   : pread(cb->aio_fildes, buf, remaining, off);
                else
                    r = positional ? write(cb->aio_fildes, buf, remaining)
                                   : pwrite(cb->aio_fildes, buf, remaining, off);
                if (r < 0) {
                    if (errno == EINTR)
                        continue;
                    err = errno;
                    total = -1;
                    break;
                }
                if (r == 0)
                    break; // End of file.
                buf += r;
                remaining -= static_cast<size_t>(r);
                if (!positional)
                    off += r;
                total += r;
            }
            res = total;
        } else {
            res = fsync(cb->aio_fildes);
            err = res < 0 ? errno : 0;
        }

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

        // Deliver the per-operation completion notification, if requested.
        if (__atomic_load_n(&cb->__cancelled, __ATOMIC_ACQUIRE) == 0
            && cb->aio_sigevent.sigev_notify == SIGEV_SIGNAL && cb->aio_sigevent.sigev_signo > 0)
            (void)sigqueue(getpid(), cb->aio_sigevent.sigev_signo, cb->aio_sigevent.sigev_value);
        auto& transport = victorios::libc::detail::syscallTransport();
        (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWake),
            reinterpret_cast<uint64_t>(&cb->__done), 0x7FFFFFFFULL, 0ULL);
    }
}

/// @brief Spawn a detached worker thread to execute `op` for `cb`.
/// @param cb Target asynchronous I/O control block.
/// @param op Operation opcode (`LIO_READ`, `LIO_WRITE`, or `LIO_NOP`).
/// @return Zero on queue success, or `-1` with `errno` set.
int submitAio(struct aiocb* cb, int op) noexcept
{
    if (cb == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (op != LIO_READ && op != LIO_WRITE && op != LIO_NOP) {
        errno = EINVAL;
        return -1;
    }
    if (op != LIO_NOP && cb->aio_reqprio < 0) {
        errno = EINVAL;
        return -1;
    }
    // `aio_fsync` validates the descriptor synchronously; read/write report
    // `EBADF` asynchronously through `aio_error` per POSIX.
    if (op == LIO_NOP) {
        if (cb->aio_fildes < 0) {
            errno = EBADF;
            return -1;
        }
        if (fcntl(cb->aio_fildes, F_GETFD) == -1)
            return -1; // `fcntl` already set `errno = EBADF`.
    }
    if (op != LIO_NOP && cb->aio_nbytes > 0U && cb->aio_buf == nullptr) {
        errno = EFAULT;
        return -1;
    }
    if (op != LIO_NOP && cb->aio_offset < 0) {
        // A negative offset is only meaningful for non-seekable descriptors.
        errno = 0;
        if (lseek(cb->aio_fildes, 0, SEEK_CUR) != static_cast<off_t>(-1) || errno != ESPIPE) {
            errno = EINVAL;
            return -1;
        }
    }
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
    bool hasWorker = false;
    for (size_t i = 0U; i < g_aioWorkerCount; ++i) {
        if (g_aioWorkerFds[i] == cb->aio_fildes) {
            hasWorker = true;
            break;
        }
    }
    if (!hasWorker && g_aioWorkerCount < kMaxAioActive) {
        g_aioWorkerFds[g_aioWorkerCount++] = cb->aio_fildes;
        needWorker = true;
    }
    (void)pthread_mutex_unlock(&g_aioMutex);

    if (needWorker) {
        int* fdArg = static_cast<int*>(malloc(sizeof(int)));
        if (fdArg == nullptr) {
            (void)pthread_mutex_lock(&g_aioMutex);
            removeWorkerFdLocked(cb->aio_fildes);
            for (size_t i = 0U; i < g_aioCount; ++i) {
                if (g_aioQueue[i].cb == cb) {
                    removeAioAtLocked(i);
                    break;
                }
            }
            (void)pthread_mutex_unlock(&g_aioMutex);
            __atomic_store_n(&cb->__error_code, EAGAIN, __ATOMIC_RELEASE);
            __atomic_store_n(&cb->__done, 1, __ATOMIC_RELEASE);
            errno = EAGAIN;
            return -1;
        }
        *fdArg = cb->aio_fildes;
        pthread_attr_t attr { };
        (void)pthread_attr_init(&attr);
        (void)pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
        pthread_t th = 0U;
        const int rc = pthread_create(&th, &attr, runAioFdWorker, fdArg);
        (void)pthread_attr_destroy(&attr);
        if (rc != 0) {
            free(fdArg);
            (void)pthread_mutex_lock(&g_aioMutex);
            removeWorkerFdLocked(cb->aio_fildes);
            for (size_t i = 0U; i < g_aioCount; ++i) {
                if (g_aioQueue[i].cb == cb) {
                    removeAioAtLocked(i);
                    break;
                }
            }
            (void)pthread_mutex_unlock(&g_aioMutex);
            __atomic_store_n(&cb->__error_code, rc, __ATOMIC_RELEASE);
            __atomic_store_n(&cb->__done, 1, __ATOMIC_RELEASE);
            errno = rc;
            return -1;
        }
    }
    return 0;
}

/// @brief Watcher argument for a `lio_listio` batch completion signal.
struct LioBatch {
    /// @brief Number of control blocks in `list`.
    int nent { 0 };
    /// @brief Heap copy of the control block pointer array.
    struct aiocb** list { nullptr };
    /// @brief Batch completion signal event.
    struct sigevent sig { };
};

/// @brief Wait for a `lio_listio` batch and raise its `SIGEV_SIGNAL` notification.
/// @param rawArg Heap-allocated `LioBatch` pointer.
/// @return Always `nullptr`.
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
    free(batch->list);
    free(batch);
    return nullptr;
}

} // namespace

extern "C" {

/// @brief Queue an asynchronous read operation for `aiocbp`.
/// @param aiocbp Asynchronous I/O control block pointer.
/// @return Zero on queue success, or `-1` on error.
int aio_read(struct aiocb* aiocbp)
{
    return submitAio(aiocbp, LIO_READ);
}

/// @brief Queue an asynchronous write operation for `aiocbp`.
/// @param aiocbp Asynchronous I/O control block pointer.
/// @return Zero on queue success, or `-1` on error.
int aio_write(struct aiocb* aiocbp)
{
    return submitAio(aiocbp, LIO_WRITE);
}

/// @brief Query completion error status of `aiocbp`.
/// @param aiocbp Asynchronous I/O control block pointer.
/// @return Zero on success, `EINPROGRESS` while pending, or positive `errno`.
int aio_error(const struct aiocb* aiocbp)
{
    if (aiocbp == nullptr)
        return EINVAL;
    const int err = __atomic_load_n(&aiocbp->__error_code, __ATOMIC_ACQUIRE);
    const int done = __atomic_load_n(&aiocbp->__done, __ATOMIC_ACQUIRE);
    // A zeroed block that was never submitted does not refer to an operation.
    if (err == 0 && done == 0)
        return EINVAL;
    return err;
}

/// @brief Collect return value of completed asynchronous operation `aiocbp`.
/// @param aiocbp Asynchronous I/O control block pointer.
/// @return Byte count on success, or `-1` on error.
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
    const int err = __atomic_load_n(&aiocbp->__error_code, __ATOMIC_ACQUIRE);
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
int aio_suspend(const struct aiocb* const list[], int nent, const struct timespec* timeout)
{
    if (list == nullptr || nent < 0) {
        errno = EINVAL;
        return -1;
    }
    uint64_t ticksLeft = 0ULL;
    bool hasTimeout = false;
    if (timeout != nullptr) {
        if (timeout->tv_sec < 0 || timeout->tv_nsec < 0 || timeout->tv_nsec >= 1000000000L) {
            errno = EINVAL;
            return -1;
        }
        hasTimeout = true;
        const int64_t ns = static_cast<int64_t>(timeout->tv_sec) * 1000000000LL + timeout->tv_nsec;
        ticksLeft = ns > 0LL
            ? static_cast<uint64_t>((ns + static_cast<int64_t>(victorios::abi::kNsPerTick) - 1LL)
                  / static_cast<int64_t>(victorios::abi::kNsPerTick))
            : 0ULL;
    }

    auto& transport = victorios::libc::detail::syscallTransport();
    for (;;) {
        const struct aiocb* firstPending = nullptr;
        for (int i = 0; i < nent; ++i) {
            if (list[i] == nullptr)
                continue;
            if (__atomic_load_n(&list[i]->__done, __ATOMIC_ACQUIRE) != 0)
                return 0;
            if (firstPending == nullptr)
                firstPending = list[i];
        }
        if (firstPending == nullptr)
            return 0;
        if (hasTimeout && ticksLeft == 0ULL) {
            errno = EAGAIN;
            return -1;
        }
        const uint64_t step = hasTimeout ? (ticksLeft > 1ULL ? 1ULL : ticksLeft) : 1ULL;
        (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWait),
            reinterpret_cast<uint64_t>(&firstPending->__done), 0ULL, step);
        if (hasTimeout)
            ticksLeft -= step;
    }
}

/// @brief Attempt to cancel pending asynchronous operations on `fildes`.
/// @param fildes Target file descriptor.
/// @param aiocbp Specific control block to cancel, or `NULL`.
/// @return `AIO_CANCELED`, `AIO_NOTCANCELED`, `AIO_ALLDONE`, or `-1`.
int aio_cancel(int fildes, struct aiocb* aiocbp)
{
    if (fildes < -1 || (fildes == -1 && aiocbp == nullptr)) {
        errno = EBADF;
        return -1;
    }
    if (aiocbp != nullptr && fildes != -1 && aiocbp->aio_fildes != fildes) {
        // The control block does not refer to an operation on `fildes`.
        return (__atomic_load_n(&aiocbp->__done, __ATOMIC_ACQUIRE) != 0) ? AIO_ALLDONE : AIO_NOTCANCELED;
    }
    int canceled = 0;
    int notCanceled = 0;
    auto& transport = victorios::libc::detail::syscallTransport();
    (void)pthread_mutex_lock(&g_aioMutex);
    size_t i = 0U;
    while (i < g_aioCount) {
        AioQueueEntry& entry = g_aioQueue[i];
        struct aiocb* cb = entry.cb;
        const int fd = entry.fildes;
        bool match = false;
        if (aiocbp != nullptr) {
            if (cb == aiocbp && (fildes == -1 || fd == fildes))
                match = true;
        } else if (fildes == -1 || fd == fildes) {
            match = true;
        }
        if (!match) {
            ++i;
            continue;
        }
        if (entry.inFlight) {
            ++notCanceled;
            ++i;
            continue;
        }
        __atomic_store_n(&cb->__cancelled, 1, __ATOMIC_RELEASE);
        __atomic_store_n(&cb->__error_code, ECANCELED, __ATOMIC_RELEASE);
        cb->__return_value = -1;
        __atomic_store_n(&cb->__done, 1, __ATOMIC_RELEASE);
        removeAioAtLocked(i);
        (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWake),
            reinterpret_cast<uint64_t>(&cb->__done), 0x7FFFFFFFULL, 0ULL);
        // Cancelled operations still raise their completion notification.
        if (cb->aio_sigevent.sigev_notify == SIGEV_SIGNAL && cb->aio_sigevent.sigev_signo > 0)
            (void)sigqueue(getpid(), cb->aio_sigevent.sigev_signo, cb->aio_sigevent.sigev_value);
        ++canceled;
    }
    (void)pthread_mutex_unlock(&g_aioMutex);
    if (notCanceled > 0)
        return AIO_NOTCANCELED;
    if (canceled > 0)
        return AIO_CANCELED;
    return AIO_ALLDONE;
}

/// @brief Queue an asynchronous file synchronisation on `aiocbp->aio_fildes`.
/// @param op Sync mode (`O_SYNC` or `O_DSYNC`).
/// @param aiocbp Asynchronous I/O control block pointer.
/// @return Zero on queue success, or `-1` on error.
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
int lio_listio(int mode, struct aiocb* const __restrict list[], int nent,
    struct sigevent* __restrict sig)
{
    if (list == nullptr || nent < 0 || (mode != LIO_WAIT && mode != LIO_NOWAIT)) {
        errno = EINVAL;
        return -1;
    }
    bool anyFailed = false;
    for (int i = 0; i < nent; ++i) {
        if (list[i] == nullptr)
            continue;
        const int opcode = list[i]->aio_lio_opcode;
        if (opcode == LIO_NOP)
            continue;
        if (opcode != LIO_READ && opcode != LIO_WRITE) {
            list[i]->__error_code = EINVAL;
            list[i]->__done = 1;
            anyFailed = true;
            continue;
        }
        if (submitAio(list[i], opcode) != 0)
            anyFailed = true;
    }
    if (mode == LIO_WAIT) {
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
        if (anyFailed) {
            errno = EIO;
            return -1;
        }
    } else if (anyFailed) {
        errno = EIO;
        return -1;
    } else if (sig != nullptr && sig->sigev_notify == SIGEV_SIGNAL) {
        // LIO_NOWAIT with a batch signal: watch completion on a detached thread.
        auto* batch = static_cast<LioBatch*>(malloc(sizeof(LioBatch)));
        auto** copy = static_cast<struct aiocb**>(malloc(static_cast<size_t>(nent) * sizeof(void*)));
        if (batch == nullptr || copy == nullptr) {
            free(batch);
            free(copy);
            errno = EAGAIN;
            return -1;
        }
        for (int i = 0; i < nent; ++i)
            copy[i] = list[i];
        batch->nent = nent;
        batch->list = copy;
        batch->sig = *sig;
        pthread_attr_t attr { };
        (void)pthread_attr_init(&attr);
        (void)pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
        pthread_t th = 0U;
        const int rc = pthread_create(&th, &attr, runLioWatcher, batch);
        (void)pthread_attr_destroy(&attr);
        if (rc != 0) {
            free(copy);
            free(batch);
            errno = rc;
            return -1;
        }
    }
    return 0;
}

} // extern "C"
