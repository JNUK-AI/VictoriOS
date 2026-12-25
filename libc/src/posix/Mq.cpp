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

namespace {

/// @brief Maximum concurrently open message-queue descriptors per process.
constexpr size_t kMaxMqDescs = 32U;

/// @brief Per-process message-queue descriptor mapping `mqd_t` to server state.
struct MqDesc {
    /// @brief True while this descriptor slot is allocated.
    bool used { false };
    /// @brief Queue index inside `posix.elf`.
    int32_t serverId { -1 };
    /// @brief Open flags (`O_RDONLY`/`O_WRONLY`/`O_RDWR`) captured at `mq_open`.
    int oflag { 0 };
    /// @brief Per-descriptor queue flags (`O_NONBLOCK` bit) from `mq_open`/`mq_setattr`.
    long flags { 0L };
};

/// @brief Static pool of message-queue descriptors (`mqd_t` is slot + 1).
MqDesc g_mqDescs[kMaxMqDescs] { };

/// @brief Map a server status to `errno`, fixing the `EMSGSIZE` code point.
/// @param rc Negative kernel status from `posix.elf`.
/// @return The `errno` value to report.
int mqErrno(int64_t rc) noexcept
{
    if (rc == victorios::abi::kErrMsgSize)
        return EMSGSIZE;
    return victorios::libc::toErrno(rc);
}

/// @brief Look up a descriptor slot.
/// @param mqdes Descriptor returned by `mq_open`.
/// @return Slot pointer, or `nullptr` when invalid.
MqDesc* mqDescLookup(mqd_t mqdes) noexcept
{
    if (mqdes <= 0 || static_cast<size_t>(mqdes) > kMaxMqDescs)
        return nullptr;
    MqDesc* d = &g_mqDescs[static_cast<size_t>(mqdes - 1)];
    return d->used ? d : nullptr;
}

/// @brief Allocate a descriptor slot for a server queue.
/// @param serverId Queue index inside `posix.elf`.
/// @param oflag Open flags.
/// @return New `mqd_t`, or `-1` when the table is full.
mqd_t mqDescAlloc(int32_t serverId, int oflag) noexcept
{
    for (size_t i = 0U; i < kMaxMqDescs; ++i) {
        if (!g_mqDescs[i].used) {
            g_mqDescs[i].used     = true;
            g_mqDescs[i].serverId = serverId;
            g_mqDescs[i].oflag    = oflag;
            g_mqDescs[i].flags    = (oflag & O_NONBLOCK) != 0 ? O_NONBLOCK : 0L;
            return static_cast<mqd_t>(i + 1);
        }
    }
    return -1;
}

/// @brief Per-signal delivery counters already observed by one blocking loop.
using MqSigSeen = uint64_t[65];

/// @brief True when a freshly delivered non-`SA_RESTART` signal needs an `EINTR` return.
/// @param seen In/out per-signal delivery counters already observed.
/// @return True when a blocking call must return `-1` with `errno = EINTR`.
bool mqSignalInterrupted(uint64_t* seen) noexcept
{
    return victorios::libc::sigConsumeEintrCounts(seen);
}

/// @brief Snapshot the per-signal delivery counters into a fresh seen array.
/// @param seen Output array of 65 counters.
void mqSigSeenInit(uint64_t* seen) noexcept
{
    for (int i = 0; i < 65; ++i)
        seen[i] = victorios::libc::sigDeliveredCounts[i];
}

/// @brief Single non-blocking send attempt against `posix.elf`.
/// @param d Descriptor slot (access mode and priority already validated).
/// @param msg_ptr Payload bytes.
/// @param msg_len Payload length.
/// @param msg_prio Message priority.
/// @return Zero on success, or `-1` with `errno` set (`EAGAIN` when full).
int mqSendOnce(MqDesc* d, const char* msg_ptr, size_t msg_len, unsigned msg_prio) noexcept
{
    (void)victorios::libc::detail::ipcClient().copyData(msg_ptr, msg_len);
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::MqSend,
        static_cast<uint64_t>(d->serverId), static_cast<uint64_t>(msg_prio), static_cast<uint64_t>(msg_len), rep);
    if (rc == 0LL)
        return 0;
    errno = rc == victorios::abi::kErrAgain ? EAGAIN : mqErrno(rc);
    return -1;
}

/// @brief Single non-blocking receive attempt against `posix.elf`.
/// @param d Descriptor slot (access mode already validated).
/// @param msg_ptr Destination buffer.
/// @param msg_len Buffer capacity.
/// @param msg_prio Output received priority, or `NULL`.
/// @return Payload length, or `-1` with `errno` set (`EAGAIN` when empty).
ssize_t mqRecvOnce(MqDesc* d, char* msg_ptr, size_t msg_len, unsigned* msg_prio) noexcept
{
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::MqRecv, static_cast<uint64_t>(d->serverId), static_cast<uint64_t>(msg_len), 0ULL, rep);
    if (rc == 0LL) {
        const size_t maxLen = msg_len < victorios::ipc::kIpcDataMax ? msg_len : victorios::ipc::kIpcDataMax;
        const size_t outLen = static_cast<size_t>(rep.regs[1]) < maxLen ? static_cast<size_t>(rep.regs[1]) : maxLen;
        auto* shared        = victorios::libc::detail::syscallTransport().sharedBuffer();
        (void)victorios::libc::memCpy(msg_ptr, shared->data, outLen);
        if (msg_prio != nullptr)
            *msg_prio = static_cast<unsigned>(rep.regs[2]);
        return static_cast<ssize_t>(outLen);
    }
    errno = rc == victorios::abi::kErrAgain ? EAGAIN : mqErrno(rc);
    return -1;
}

/// @brief Register or release this process as blocked in `mq_receive` on a queue.
/// @param d Descriptor slot.
/// @param delta Positive to register a waiter, negative to release one.
void mqWaiterCall(MqDesc* d, int64_t delta) noexcept
{
    victorios::ipc::IpcMessage rep { };
    (void)victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::MqWaiter, static_cast<uint64_t>(d->serverId), static_cast<uint64_t>(delta), 0ULL, rep);
}

/// @brief Maximum concurrently open named semaphore handles per process.
constexpr size_t kMaxNamedSemHandles = 16U;

/// @brief Static pool of named semaphore descriptors.
sem_t g_namedSems[kMaxNamedSemHandles] { };

/// @brief One-time initialiser marking every named slot free (`namedId = -1`).
bool g_namedSemInit = []() {
    for (size_t i = 0U; i < kMaxNamedSemHandles; ++i)
        g_namedSems[i].namedId = -1;
    return true;
}();

/// @brief Find a free named semaphore slot.
/// @return Slot index, or -1 when full.
int allocNamedSemSlot() noexcept
{
    for (size_t i = 0U; i < kMaxNamedSemHandles; ++i) {
        if (g_namedSems[i].namedId < 0)
            return static_cast<int>(i);
    }
    return -1;
}

/// @brief Copy a queue name into the shared path slot.
/// @param name Queue name beginning with '/'.
/// @return Path byte length excluding null, or 0 on error.
size_t copyMqName(const char* name) noexcept
{
    if (name == nullptr || name[0] != '/')
        return 0U;
    return victorios::libc::detail::ipcClient().copyPath(name);
}

} // namespace

extern "C" {

/// @brief Open a POSIX message queue.
/// @param name Queue name beginning with '/'.
/// @param oflag Open flags.
/// @param ... Optional `mode` and `struct mq_attr*` when `O_CREAT` is set.
/// @return Queue descriptor (index + 1), or `-1` on error.
mqd_t mq_open(const char* name, int oflag, ...)
{
    victorios::libc::detail::IpcLockGuard lock;
    const size_t len = copyMqName(name);
    if (len == 0U) {
        errno = EINVAL;
        return -1;
    }
    victorios::sys::PosixMqAttr attr { };
    uint32_t mode = 0644U;
    if ((oflag & O_CREAT) != 0) {
        // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
        va_list ap;
        va_start(ap, oflag);
        mode                           = va_arg(ap, mode_t);
        const struct mq_attr* userAttr = va_arg(ap, struct mq_attr*);
        va_end(ap);
        if (userAttr != nullptr) {
            attr.maxmsg  = userAttr->mq_maxmsg;
            attr.msgsize = userAttr->mq_msgsize;
            attr.flags   = userAttr->mq_flags;
        }
    }
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    (void)victorios::libc::memCpy(shared->data, &attr, sizeof(attr));
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::MqOpen,
        static_cast<uint64_t>(len), static_cast<uint64_t>(oflag), static_cast<uint64_t>(mode), rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    const mqd_t mqdes = mqDescAlloc(static_cast<int32_t>(rep.regs[1]), oflag);
    if (mqdes < 0) {
        (void)victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::MqClose, rep.regs[1], 0ULL, 0ULL, rep);
        errno = EMFILE;
        return -1;
    }
    return mqdes;
}

/// @brief Close a POSIX message queue descriptor.
/// @param mqdes Queue descriptor from `mq_open`.
/// @return Zero on success, or `-1` with `errno = EBADF` for invalid descriptors.
int mq_close(mqd_t mqdes)
{
    MqDesc* d = mqDescLookup(mqdes);
    if (d == nullptr) {
        errno = EBADF;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::MqClose, static_cast<uint64_t>(d->serverId), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    d->used     = false;
    d->serverId = -1;
    return 0;
}

/// @brief Remove a POSIX message queue name.
/// @param name Queue name.
/// @return Zero on success, or `-1`.
int mq_unlink(const char* name)
{
    victorios::libc::detail::IpcLockGuard lock;
    const size_t len = copyMqName(name);
    if (len == 0U) {
        errno = EINVAL;
        return -1;
    }
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::MqUnlink, static_cast<uint64_t>(len), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Send a message to a queue.
/// @param mqdes Queue descriptor opened for writing.
/// @param msg_ptr Payload bytes.
/// @param msg_len Payload length.
/// @param msg_prio Message priority.
/// @return Zero on success, or `-1`.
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
    victorios::libc::detail::IpcLockGuard lock;
    uint64_t sigSeen[65] { };
    mqSigSeenInit(sigSeen);
    for (;;) {
        if (mqSendOnce(d, msg_ptr, msg_len, msg_prio) == 0)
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
/// @param absTimeout Absolute deadline.
/// @return True when the deadline has passed.
static bool mqDeadlineReached(const struct timespec* absTimeout) noexcept
{
    if (absTimeout == nullptr)
        return false;
    struct timespec now { };
    (void)clock_gettime(CLOCK_REALTIME, &now);
    return now.tv_sec > absTimeout->tv_sec || (now.tv_sec == absTimeout->tv_sec && now.tv_nsec >= absTimeout->tv_nsec);
}

/// @brief Validate an absolute timeout passed to timed message-queue calls.
/// @param absTimeout Absolute deadline pointer.
/// @return True when the deadline is valid.
static bool mqValidTimeout(const struct timespec* absTimeout) noexcept
{
    return absTimeout != nullptr && absTimeout->tv_nsec >= 0L && absTimeout->tv_nsec < 1000000000L;
}

/// @brief Validate descriptor and buffer for a message-queue receive operation.
/// @param mqdes Queue descriptor.
/// @param msgPtr Destination buffer.
/// @return Descriptor pointer on success, or `nullptr` with `errno` set.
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
/// @param mqdes Queue descriptor.
/// @param msgPtr Payload buffer.
/// @param msgPrio Message priority.
/// @return Descriptor pointer on success, or `nullptr` with `errno` set.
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
/// @param d Validated queue descriptor.
/// @param msgPtr Destination buffer.
/// @param msgLen Buffer capacity.
/// @param msgPrio Output received priority, or `NULL`.
/// @param absTimeout Optional absolute deadline, or `NULL`.
/// @return Payload length on success, or `-1`.
static ssize_t mqReceiveLoop(
    MqDesc* d, char* msgPtr, size_t msgLen, unsigned* msgPrio, const struct timespec* absTimeout) noexcept
{
    victorios::libc::detail::IpcLockGuard lock;
    uint64_t sigSeen[65] { };
    mqSigSeenInit(sigSeen);
    bool waiting = false;
    for (;;) {
        const ssize_t rc = mqRecvOnce(d, msgPtr, msgLen, msgPrio);
        if (rc >= 0 || errno != EAGAIN) {
            if (waiting)
                mqWaiterCall(d, -1LL);
            return rc >= 0 ? rc : -1;
        }
        if ((d->flags & O_NONBLOCK) != 0L)
            return -1;
        if (!waiting) {
            mqWaiterCall(d, 1LL);
            waiting = true;
        }
        if (mqSignalInterrupted(sigSeen)) {
            mqWaiterCall(d, -1LL);
            errno = EINTR;
            return -1;
        }
        if (mqDeadlineReached(absTimeout)) {
            mqWaiterCall(d, -1LL);
            errno = ETIMEDOUT;
            return -1;
        }
        for (int spin = 0; spin < 1000; ++spin)
            (void)spin;
    }
}

/// @brief Receive the highest-priority message from a queue.
/// @param mqdes Queue descriptor opened for reading.
/// @param msg_ptr Destination buffer.
/// @param msg_len Buffer capacity.
/// @param msg_prio Output received priority, or `NULL`.
/// @return Payload length on success, or `-1`.
ssize_t mq_receive(mqd_t mqdes, char* msg_ptr, size_t msg_len, unsigned* msg_prio)
{
    MqDesc* d = mqValidateRecv(mqdes, msg_ptr);
    if (d == nullptr)
        return -1;
    return mqReceiveLoop(d, msg_ptr, msg_len, msg_prio, nullptr);
}

/// @brief Query queue attributes.
/// @param mqdes Queue descriptor.
/// @param attr Output attributes.
/// @return Zero on success, or `-1`.
int mq_getattr(mqd_t mqdes, struct mq_attr* attr)
{
    MqDesc* d = mqDescLookup(mqdes);
    if (d == nullptr || attr == nullptr) {
        errno = EBADF;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::MqGetAttr, static_cast<uint64_t>(d->serverId), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    victorios::sys::PosixMqAttr wire { };
    (void)victorios::libc::memCpy(&wire, shared->data, sizeof(wire));
    // mq_flags is per open file description, so report the descriptor flags.
    attr->mq_flags   = d->flags;
    attr->mq_maxmsg  = wire.maxmsg;
    attr->mq_msgsize = wire.msgsize;
    attr->mq_curmsgs = wire.curmsgs;
    return 0;
}

/// @brief Set queue attributes; only `mq_flags` changes.
/// @param mqdes Queue descriptor.
/// @param newattr New attributes.
/// @param oldattr Optional previous attributes output, or `NULL`.
/// @return Zero on success, or `-1`.
int mq_setattr(mqd_t mqdes, const struct mq_attr* newattr, struct mq_attr* oldattr)
{
    MqDesc* d = mqDescLookup(mqdes);
    if (d == nullptr || newattr == nullptr) {
        errno = EBADF;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    if (oldattr != nullptr && mq_getattr(mqdes, oldattr) != 0)
        return -1;
    // Only mq_flags may change, and it is per open file description.
    d->flags = newattr->mq_flags;
    victorios::sys::PosixMqAttr wire { };
    wire.flags   = newattr->mq_flags;
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    (void)victorios::libc::memCpy(shared->data, &wire, sizeof(wire));
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::MqSetAttr, static_cast<uint64_t>(d->serverId), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Send a message with an absolute deadline (client-side retry).
/// @param mqdes Queue descriptor.
/// @param msg_ptr Payload bytes.
/// @param msg_len Payload length.
/// @param msg_prio Message priority.
/// @param abs_timeout Absolute `CLOCK_REALTIME` deadline, or `NULL`.
/// @return Zero on success, or `-1` with `errno = ETIMEDOUT`.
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
    uint64_t sigSeen[65] { };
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
/// @param mqdes Queue descriptor.
/// @param msg_ptr Destination buffer.
/// @param msg_len Buffer capacity.
/// @param msg_prio Output received priority, or `NULL`.
/// @param abs_timeout Absolute `CLOCK_REALTIME` deadline, or `NULL`.
/// @return Payload length on success, or `-1` with `errno = ETIMEDOUT`.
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
/// @param mqdes Queue descriptor from `mq_open`.
/// @param sevp Notification request, or `NULL` to deregister.
/// @return Zero on success, or `-1` (`EBADF`, `EBUSY`, or `EINVAL`).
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
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::MqNotify,
        static_cast<uint64_t>(d->serverId), static_cast<uint64_t>(signo), enable, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Map the shared backing futex page for a newly opened named semaphore.
/// @param sem Named semaphore handle slot.
/// @param serverId Server semaphore identifier.
static void mapNamedSemSharedPage(sem_t& sem, uint64_t serverId) noexcept
{
    victorios::ipc::IpcMessage infoRep { };
    const int64_t irc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::SemInfo, serverId, 0ULL, 0ULL, infoRep);
    if (irc != 0LL || infoRep.regs[1] == 0ULL || infoRep.transferCapSlot == victorios::ipc::kInvalidCapSlot)
        return;
    constexpr uint64_t kClientSharedMapRecvSlot = 3ULL;
    const int64_t mapped                        = victorios::libc::detail::syscallTransport().syscall4(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::VmMapShared), 0ULL, kClientSharedMapRecvSlot, 4096ULL,
        3ULL);
    (void)victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::CapRevoke), kClientSharedMapRecvSlot, 0ULL, 0ULL);
    if (mapped > 0LL)
        sem.sharedMap = __builtin_bit_cast(void*, static_cast<uintptr_t>(mapped));
}

/// @brief Open or create a named semaphore backed by `posix.elf`.
/// @param name Semaphore name beginning with '/'.
/// @param oflag Open flags (`O_CREAT`, `O_EXCL`).
/// @param ... Optional `mode_t mode` and `unsigned value` when `O_CREAT` is set.
/// @return Pointer to a static `sem_t`, or `SEM_FAILED` on error.
sem_t* sem_open(const char* name, int oflag, ...)
{
    victorios::libc::detail::IpcLockGuard lock;
    const size_t len = copyMqName(name);
    if (len == 0U) {
        errno = EINVAL;
        return SEM_FAILED;
    }
    uint32_t mode  = 0644U;
    uint32_t value = 0U;
    if ((oflag & O_CREAT) != 0) {
        // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
        va_list ap;
        va_start(ap, oflag);
        mode  = va_arg(ap, mode_t);
        value = va_arg(ap, unsigned int);
        va_end(ap);
    }
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::SemOpen,
        static_cast<uint64_t>(len), static_cast<uint64_t>(oflag),
        (static_cast<uint64_t>(value) << 16U) | (static_cast<uint64_t>(mode) & 0xFFFFULL), rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return SEM_FAILED;
    }
    const int serverId = static_cast<int>(rep.regs[1]);
    for (size_t i = 0U; i < kMaxNamedSemHandles; ++i) {
        if (g_namedSems[i].namedId == serverId)
            return &g_namedSems[i];
    }
    const int slot = allocNamedSemSlot();
    if (slot < 0) {
        (void)victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::SemClose, rep.regs[1], 0ULL, 0ULL, rep);
        errno = ENOMEM;
        return SEM_FAILED;
    }
    g_namedSems[static_cast<size_t>(slot)] = sem_t { 0, 0, serverId, nullptr };
    mapNamedSemSharedPage(g_namedSems[static_cast<size_t>(slot)], rep.regs[1]);
    return &g_namedSems[static_cast<size_t>(slot)];
}

/// @brief Close a named semaphore handle without removing the name.
/// @param sem Semaphore pointer from `sem_open`.
/// @return Zero on success, or `-1`.
int sem_close(sem_t* sem)
{
    if (sem == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (sem->namedId < 0)
        return 0; // already closed: idempotent success for reopened handles
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::SemClose, static_cast<uint64_t>(sem->namedId), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    sem->namedId = -1;
    return 0;
}

/// @brief Remove a named semaphore from the namespace.
/// @param name Semaphore name.
/// @return Zero on success, or `-1`.
int sem_unlink(const char* name)
{
    victorios::libc::detail::IpcLockGuard lock;
    const size_t len = copyMqName(name);
    if (len == 0U) {
        errno = EINVAL;
        return -1;
    }
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::SemUnlink, static_cast<uint64_t>(len), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Named-semaphore wait routed through `posix.elf` (`cmd=1`).
/// @param namedId Semaphore index in `posix.elf`.
/// @param nonblock True for `sem_trywait` semantics.
/// @return Zero on success, or negative errno.
int64_t namedSemWait(int namedId, bool nonblock) noexcept
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    return victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::PosixSemCtl, static_cast<uint64_t>(namedId), 1ULL, nonblock ? 1ULL : 0ULL, rep);
}

/// @brief Named-semaphore post routed through `posix.elf` (`cmd=2`).
/// @param namedId Semaphore index in `posix.elf`.
/// @return Zero on success, or negative errno.
int64_t namedSemPost(int namedId) noexcept
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    return victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::PosixSemCtl, static_cast<uint64_t>(namedId), 2ULL, 0ULL, rep);
}

/// @brief Named-semaphore value query routed through `posix.elf` (`cmd=3`).
/// @param namedId Semaphore index in `posix.elf`.
/// @param out Output value.
/// @return Zero on success, or negative errno.
int64_t namedSemGetValue(int namedId, int& out) noexcept
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::PosixSemCtl, static_cast<uint64_t>(namedId), 3ULL, 0ULL, rep);
    if (rc == 0LL)
        out = static_cast<int>(static_cast<int64_t>(rep.regs[1]));
    return rc;
}

} // namespace
// clean-allow: CC-002
/// @brief Send a message before `abs_timeout` measured on `clock_id`.
/// @param mqdes Queue descriptor.
/// @param msg_ptr Payload bytes.
/// @param msg_len Payload length.
/// @param msg_prio Message priority.
/// @param clock_id Clock identifier (`CLOCK_REALTIME` or `CLOCK_MONOTONIC`).
/// @param abs_timeout Absolute deadline, or `NULL`.
/// @return Zero on success, or `-1` with `errno` set.
extern "C" int mq_clocksend(mqd_t mqdes, const char* msg_ptr, size_t msg_len, unsigned msg_prio, clockid_t clock_id,
    const struct timespec* abs_timeout)
{
    if (clock_id != CLOCK_REALTIME && clock_id != CLOCK_MONOTONIC) {
        errno = EINVAL;
        return -1;
    }
    return mq_timedsend(mqdes, msg_ptr, msg_len, msg_prio, abs_timeout);
}
// clean-allow: CC-002
/// @brief Receive a message before `abs_timeout` measured on `clock_id`.
/// @param mqdes Queue descriptor.
/// @param msg_ptr Destination buffer.
/// @param msg_len Buffer capacity.
/// @param msg_prio Output received priority, or `NULL`.
/// @param clock_id Clock identifier (`CLOCK_REALTIME` or `CLOCK_MONOTONIC`).
/// @param abs_timeout Absolute deadline, or `NULL`.
/// @return Payload length on success, or `-1` with `errno` set.
extern "C" ssize_t mq_clockreceive(mqd_t mqdes, char* msg_ptr, size_t msg_len, unsigned* msg_prio, clockid_t clock_id,
    const struct timespec* abs_timeout)
{
    if (clock_id != CLOCK_REALTIME && clock_id != CLOCK_MONOTONIC) {
        errno = EINVAL;
        return -1;
    }
    return mq_timedreceive(mqdes, msg_ptr, msg_len, msg_prio, abs_timeout);
}
