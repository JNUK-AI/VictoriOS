#include "../ipc/IpcClient.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"
#include "victorios/libc/SignalOps.hpp"
#include "victorios/libc/StringOps.hpp"
#include "victorios/sys/PosixMqTable.hpp"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <mqueue.h>
#include <semaphore.h>
#include <signal.h>
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#pragma GCC visibility push(hidden)
/// @brief Internal message queue helpers shared across queue translation units.
namespace victorios::libc::mq_internal {

/// @brief Process-local message queue descriptor table entry.
struct MqDesc {
    /// @brief True when this descriptor slot is allocated.
    bool used { false };
    /// @brief Backing server queue identifier.
    int32_t serverId { -1 };
    /// @brief Open flags captured at queue creation.
    int oflag { 0 };
    /// @brief Mutable descriptor flags such as non-blocking mode.
    long flags { 0L };
};

/// @brief Convert a negative server status code into a POSIX errno value.
int mqErrno(int64_t rc) noexcept;
/// @brief Look up an active message queue descriptor by handle.
MqDesc* mqDescLookup(mqd_t mqdes) noexcept;
/// @brief Allocate a queue descriptor slot for a backing server queue.
mqd_t mqDescAlloc(int32_t serverId, int oflag) noexcept;
/// @brief Capture baseline signal delivery counters before blocking.
void mqSigSeenInit(uint64_t* seen) noexcept;
/// @brief Check whether a signal interrupted a blocking queue wait.
bool mqSignalInterrupted(uint64_t* seen) noexcept;
/// @brief Perform one non-blocking send attempt.
int mqSendOnce(MqDesc* d, const char* msgPtr, size_t msgLen, unsigned msgPrio) noexcept;
/// @brief Perform one non-blocking receive attempt.
ssize_t mqRecvOnce(MqDesc* d, char* msgPtr, size_t msgLen, unsigned* msgPrio) noexcept;
/// @brief Update the server waiter count for a message queue.
void mqWaiterCall(MqDesc* d, int64_t delta) noexcept;
/// @brief Copy a queue name into the shared IPC path buffer.
size_t copyMqName(const char* name) noexcept;

} // namespace victorios::libc::mq_internal
#pragma GCC visibility pop

extern "C" {
using namespace victorios::libc::mq_internal;

/// @brief Send a message to a queue.
/// @satisfies POSIX-2024-FS-001-08
int mq_send(mqd_t mqdes, const char* msg_ptr, size_t msg_len, unsigned msg_prio)
{
    MqDesc* d = mqDescLookup(mqdes);
    if (d == nullptr) {
        errno = EBADF;
        return -1;
    }
    if (msg_ptr == nullptr) {
        errno = EINVAL;
        return -1;
    }
    // The descriptor must be open for writing and the priority in range.
    if ((d->oflag & O_ACCMODE) == O_RDONLY) {
        errno = EBADF;
        return -1;
    }
    if (msg_prio >= static_cast<unsigned>(MQ_PRIO_MAX)) {
        errno = EINVAL;
        return -1;
    }
    uint64_t sigSeen[65] {};
    mqSigSeenInit(sigSeen);
    for (;;) {
        int sendRc = 0;
        {
            victorios::libc::detail::IpcLockGuard lock;
            sendRc = mqSendOnce(d, msg_ptr, msg_len, msg_prio);
        }
        if (sendRc == 0)
            return 0;
        if (errno != EAGAIN)
            return -1;
        // Queue full: report EAGAIN when non-blocking, else block until a
        // receiver frees space or a signal interrupts the wait.
        if ((d->flags & O_NONBLOCK) != 0L)
            return -1;
        if (mqSignalInterrupted(sigSeen)) {
            errno = EINTR;
            return -1;
        }
        for (int spin = 0; spin < 1000; ++spin)
            (void)spin;
    }
}

/// @brief Check whether the current `CLOCK_REALTIME` has reached `absTimeout`.
/// @satisfies POSIX-2024-FS-001-08
static bool mqDeadlineReached(const struct timespec* absTimeout) noexcept
{
    if (absTimeout == nullptr)
        return false;
    struct timespec now {};
    (void)clock_gettime(CLOCK_REALTIME, &now);
    return now.tv_sec > absTimeout->tv_sec || (now.tv_sec == absTimeout->tv_sec && now.tv_nsec >= absTimeout->tv_nsec);
}

/// @brief Validate an absolute timeout passed to timed message-queue calls.
/// @satisfies POSIX-2024-FS-001-08
static bool mqValidTimeout(const struct timespec* absTimeout) noexcept
{
    return absTimeout != nullptr && absTimeout->tv_nsec >= 0L && absTimeout->tv_nsec < 1000000000L;
}

/// @brief Validate descriptor and buffer for a message-queue receive operation.
/// @satisfies POSIX-2024-FS-001-08
static MqDesc* mqValidateRecv(mqd_t mqdes, const char* msgPtr) noexcept
{
    MqDesc* d = mqDescLookup(mqdes);
    if (d == nullptr) {
        errno = EBADF;
        return nullptr;
    }
    if (msgPtr == nullptr) {
        errno = EINVAL;
        return nullptr;
    }
    if ((d->oflag & O_ACCMODE) == O_WRONLY) {
        errno = EBADF;
        return nullptr;
    }
    return d;
}

/// @brief Validate descriptor and parameters for a message-queue send operation.
/// @satisfies POSIX-2024-FS-001-08
static MqDesc* mqValidateSend(mqd_t mqdes, const char* msgPtr, unsigned msgPrio) noexcept
{
    MqDesc* d = mqDescLookup(mqdes);
    if (d == nullptr) {
        errno = EBADF;
        return nullptr;
    }
    if (msgPtr == nullptr || msgPrio >= static_cast<unsigned>(MQ_PRIO_MAX)) {
        errno = EINVAL;
        return nullptr;
    }
    if ((d->oflag & O_ACCMODE) == O_RDONLY) {
        errno = EBADF;
        return nullptr;
    }
    return d;
}

/// @brief Shared blocking receive loop for `mq_receive` and `mq_timedreceive`.
/// @satisfies POSIX-2024-FS-001-08
static ssize_t mqReceiveLoop(
    MqDesc* d, char* msgPtr, size_t msgLen, unsigned* msgPrio, const struct timespec* absTimeout) noexcept
{
    uint64_t sigSeen[65] {};
    mqSigSeenInit(sigSeen);
    bool waiting = false;
    for (;;) {
        ssize_t rc = -1;
        {
            victorios::libc::detail::IpcLockGuard lock;
            rc = mqRecvOnce(d, msgPtr, msgLen, msgPrio);
        }
        if (rc >= 0 || errno != EAGAIN) {
            if (waiting) {
                victorios::libc::detail::IpcLockGuard lock;
                mqWaiterCall(d, -1LL);
            }
            return rc >= 0 ? rc : -1;
        }
        if ((d->flags & O_NONBLOCK) != 0L)
            return -1;
        if (!waiting) {
            victorios::libc::detail::IpcLockGuard lock;
            mqWaiterCall(d, 1LL);
            waiting = true;
        }
        if (mqSignalInterrupted(sigSeen)) {
            victorios::libc::detail::IpcLockGuard lock;
            mqWaiterCall(d, -1LL);
            errno = EINTR;
            return -1;
        }
        if (mqDeadlineReached(absTimeout)) {
            victorios::libc::detail::IpcLockGuard lock;
            mqWaiterCall(d, -1LL);
            errno = ETIMEDOUT;
            return -1;
        }
        for (int spin = 0; spin < 1000; ++spin)
            (void)spin;
    }
}

/// @brief Receive the highest-priority message from a queue.
/// @satisfies POSIX-2024-FS-001-08
ssize_t mq_receive(mqd_t mqdes, char* msg_ptr, size_t msg_len, unsigned* msg_prio)
{
    MqDesc* d = mqValidateRecv(mqdes, msg_ptr);
    if (d == nullptr)
        return -1;
    return mqReceiveLoop(d, msg_ptr, msg_len, msg_prio, nullptr);
}

/// @brief Send a message with an absolute deadline (client-side retry).
/// @satisfies POSIX-2024-FS-001-08
int mq_timedsend(
    mqd_t mqdes, const char* msg_ptr, size_t msg_len, unsigned msg_prio, const struct timespec* abs_timeout)
{
    if (!mqValidTimeout(abs_timeout)) {
        errno = EINVAL;
        return -1;
    }
    MqDesc* d = mqValidateSend(mqdes, msg_ptr, msg_prio);
    if (d == nullptr)
        return -1;
    victorios::libc::detail::IpcLockGuard lock;
    uint64_t sigSeen[65] {};
    mqSigSeenInit(sigSeen);
    for (;;) {
        if (mqSendOnce(d, msg_ptr, msg_len, msg_prio) == 0)
            return 0;
        if (errno != EAGAIN && errno != EDEADLK)
            return -1;
        if ((d->flags & O_NONBLOCK) != 0L)
            return -1;
        if (mqSignalInterrupted(sigSeen)) {
            errno = EINTR;
            return -1;
        }
        if (mqDeadlineReached(abs_timeout)) {
            errno = ETIMEDOUT;
            return -1;
        }
        for (int spin = 0; spin < 1000; ++spin)
            (void)spin;
    }
}

/// @brief Receive a message with an absolute deadline (client-side retry).
/// @satisfies POSIX-2024-FS-001-08
ssize_t mq_timedreceive(
    mqd_t mqdes, char* msg_ptr, size_t msg_len, unsigned* msg_prio, const struct timespec* abs_timeout)
{
    if (!mqValidTimeout(abs_timeout)) {
        errno = EINVAL;
        return -1;
    }
    MqDesc* d = mqValidateRecv(mqdes, msg_ptr);
    if (d == nullptr)
        return -1;
    return mqReceiveLoop(d, msg_ptr, msg_len, msg_prio, abs_timeout);
}

/// @brief Register for asynchronous notification on an empty queue transition.
/// @satisfies POSIX-2024-FS-001-08
int mq_notify(mqd_t mqdes, const struct sigevent* sevp)
{
    MqDesc* d = mqDescLookup(mqdes);
    if (d == nullptr) {
        errno = EBADF;
        return -1;
    }
    int32_t signo   = 0;
    uint64_t enable = 1ULL;
    if (sevp == nullptr) {
        // A null request deregisters any existing notification.
        enable = 0ULL;
    } else if (sevp->sigev_notify == SIGEV_SIGNAL) {
        signo = sevp->sigev_signo;
    } else if (sevp->sigev_notify == SIGEV_NONE) {
        enable = 0ULL;
    } else {
        // SIGEV_THREAD and other modes are not supported.
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::MqNotify,
        static_cast<uint64_t>(d->serverId), static_cast<uint64_t>(signo), enable, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Send a message before `abs_timeout` measured on `clock_id`.
/// @satisfies POSIX-2024-FS-001-21
int mq_clocksend(mqd_t mqdes, const char* msg_ptr, size_t msg_len, unsigned msg_prio, clockid_t clock_id,
    const struct timespec* abs_timeout)
{
    if (clock_id != CLOCK_REALTIME && clock_id != CLOCK_MONOTONIC) {
        errno = EINVAL;
        return -1;
    }
    return mq_timedsend(mqdes, msg_ptr, msg_len, msg_prio, abs_timeout);
}
/// @brief Receive a message before `abs_timeout` measured on `clock_id`.
/// @satisfies POSIX-2024-FS-001-21
ssize_t mq_clockreceive(mqd_t mqdes, char* msg_ptr, size_t msg_len, unsigned* msg_prio, clockid_t clock_id,
    const struct timespec* abs_timeout)
{
    if (clock_id != CLOCK_REALTIME && clock_id != CLOCK_MONOTONIC) {
        errno = EINVAL;
        return -1;
    }
    return mq_timedreceive(mqdes, msg_ptr, msg_len, msg_prio, abs_timeout);
}

} // extern "C"
