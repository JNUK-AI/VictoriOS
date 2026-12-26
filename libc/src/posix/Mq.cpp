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
/// @satisfies POSIX-2024-FS-001-05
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
/// @brief Copy a queue name into the shared IPC path buffer. @param name Input. @return Result.
/// @brief Copy a queue name into the shared message buffer.
size_t copyMqName(const char* name) noexcept;

} // namespace victorios::libc::mq_internal
#pragma GCC visibility pop

#pragma GCC visibility push(hidden)
/// @brief Internal message queue helper definitions.
namespace victorios::libc::mq_internal {

/// @brief Maximum concurrently open message-queue descriptors per process.
constexpr size_t kMaxMqDescs = 32U;

/// @brief Static pool of message-queue descriptors (`mqd_t` is slot + 1).
MqDesc g_mqDescs[kMaxMqDescs] {};

/// @brief Map a server status to `errno`, fixing the `EMSGSIZE` code point. @param rc Input. @return Result.
/// @satisfies POSIX-2024-FS-001-05
int mqErrno(int64_t rc) noexcept
{
    if (rc == victorios::abi::kErrMsgSize)
        return EMSGSIZE;
    return victorios::libc::toErrno(rc);
}

/// @brief Look up a descriptor slot. @param mqdes Input. @return Result.
/// @satisfies POSIX-2024-FS-001-05
MqDesc* mqDescLookup(mqd_t mqdes) noexcept
{
    if (mqdes <= 0 || static_cast<size_t>(mqdes) > kMaxMqDescs)
        return nullptr;
    MqDesc* d = &g_mqDescs[static_cast<size_t>(mqdes - 1)];
    return d->used ? d : nullptr;
}

/// @brief Allocate a descriptor slot for a server queue. @param serverId Input. @param oflag Input. @return Result.
/// @satisfies POSIX-2024-FS-001-05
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

/// @brief True when a freshly delivered non-`SA_RESTART` signal needs an `EINTR` return. @param seen Input. @return
/// Result.
/// @satisfies POSIX-2024-FS-001-05
bool mqSignalInterrupted(uint64_t* seen) noexcept
{
    return victorios::libc::sigConsumeEintrCounts(seen);
}

/// @brief Snapshot the per-signal delivery counters into a fresh seen array. @param seen Input.
/// @satisfies POSIX-2024-FS-001-05
void mqSigSeenInit(uint64_t* seen) noexcept
{
    for (int i = 0; i < 65; ++i)
        seen[i] = victorios::libc::sigDeliveredCounts[i];
}

/// @brief Single non-blocking send attempt against `posix.elf`. @param d Input. @param msgPtr Input. @param msgLen
/// Input. @param msgPrio Input. @return Result.
/// @satisfies POSIX-2024-FS-001-05
int mqSendOnce(MqDesc* d, const char* msgPtr, size_t msgLen, unsigned msgPrio) noexcept
{
    (void)victorios::libc::detail::ipcClient().copyData(msgPtr, msgLen);
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::MqSend,
        static_cast<uint64_t>(d->serverId), static_cast<uint64_t>(msgPrio), static_cast<uint64_t>(msgLen), rep);
    if (rc == 0LL)
        return 0;
    errno = rc == victorios::abi::kErrAgain ? EAGAIN : mqErrno(rc);
    return -1;
}

/// @brief Single non-blocking receive attempt against `posix.elf`. @param d Input. @param msgPtr Input. @param msgLen
/// Input. @param msgPrio Input. @return Result.
/// @satisfies POSIX-2024-FS-001-05
ssize_t mqRecvOnce(MqDesc* d, char* msgPtr, size_t msgLen, unsigned* msgPrio) noexcept
{
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::MqRecv, static_cast<uint64_t>(d->serverId), static_cast<uint64_t>(msgLen), 0ULL, rep);
    if (rc == 0LL) {
        const size_t maxLen = msgLen < victorios::ipc::kIpcDataMax ? msgLen : victorios::ipc::kIpcDataMax;
        const size_t outLen = static_cast<size_t>(rep.regs[1]) < maxLen ? static_cast<size_t>(rep.regs[1]) : maxLen;
        auto* shared        = victorios::libc::detail::syscallTransport().sharedBuffer();
        (void)victorios::libc::memCpy(msgPtr, shared->data, outLen);
        if (msgPrio != nullptr)
            *msgPrio = static_cast<unsigned>(rep.regs[2]);
        return static_cast<ssize_t>(outLen);
    }
    errno = rc == victorios::abi::kErrAgain ? EAGAIN : mqErrno(rc);
    return -1;
}

/// @brief Register or release this process as blocked in `mq_receive` on a queue. @param d Input. @param delta Input.
/// @satisfies POSIX-2024-FS-001-05
void mqWaiterCall(MqDesc* d, int64_t delta) noexcept
{
    victorios::ipc::IpcMessage rep {};
    (void)victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::MqWaiter, static_cast<uint64_t>(d->serverId), static_cast<uint64_t>(delta), 0ULL, rep);
}

/// @brief Maximum concurrently open named semaphore handles per process.
constexpr size_t kMaxNamedSemHandles = 16U;

/// @brief Static pool of named semaphore descriptors.
sem_t g_namedSems[kMaxNamedSemHandles] {};

/// @brief Copy a queue name into the shared message buffer.
/// @satisfies POSIX-2024-FS-001-05
size_t copyMqName(const char* name) noexcept
{
    if (name == nullptr || name[0] != '/')
        return 0U;
    return victorios::libc::detail::ipcClient().copyPath(name);
}

} // namespace victorios::libc::mq_internal
#pragma GCC visibility pop

namespace {
using namespace victorios::libc::mq_internal;
/// @brief One-time initialiser marking every named slot free (`namedId = -1`).
bool g_namedSemInit = []() {
    for (size_t i = 0U; i < kMaxNamedSemHandles; ++i)
        g_namedSems[i].namedId = -1;
    return true;
}();

/// @brief Find a free named semaphore slot. @return Result.
/// @satisfies POSIX-2024-FS-001-19
int allocNamedSemSlot() noexcept
{
    for (size_t i = 0U; i < kMaxNamedSemHandles; ++i) {
        if (g_namedSems[i].namedId < 0)
            return static_cast<int>(i);
    }
    return -1;
}

/// @brief Copy a queue name into the shared path slot.

} // namespace

extern "C" {
using namespace victorios::libc::mq_internal;

/// @brief Open a POSIX message queue.
/// @satisfies POSIX-2024-FS-001-19
mqd_t mq_open(const char* name, int oflag, ...)
{
    victorios::libc::detail::IpcLockGuard lock;
    const size_t len = copyMqName(name);
    if (len == 0U) {
        errno = EINVAL;
        return -1;
    }
    victorios::sys::PosixMqAttr attr {};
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
    victorios::ipc::IpcMessage rep {};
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
/// @satisfies POSIX-2024-FS-001-19
int mq_close(mqd_t mqdes)
{
    MqDesc* d = mqDescLookup(mqdes);
    if (d == nullptr) {
        errno = EBADF;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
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
/// @satisfies POSIX-2024-FS-001-19
int mq_unlink(const char* name)
{
    victorios::libc::detail::IpcLockGuard lock;
    const size_t len = copyMqName(name);
    if (len == 0U) {
        errno = EINVAL;
        return -1;
    }
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::MqUnlink, static_cast<uint64_t>(len), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Query queue attributes.
/// @satisfies POSIX-2024-FS-001-19
int mq_getattr(mqd_t mqdes, struct mq_attr* attr)
{
    MqDesc* d = mqDescLookup(mqdes);
    if (d == nullptr || attr == nullptr) {
        errno = EBADF;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::MqGetAttr, static_cast<uint64_t>(d->serverId), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    victorios::sys::PosixMqAttr wire {};
    (void)victorios::libc::memCpy(&wire, shared->data, sizeof(wire));
    // mq_flags is per open file description, so report the descriptor flags.
    attr->mq_flags   = d->flags;
    attr->mq_maxmsg  = wire.maxmsg;
    attr->mq_msgsize = wire.msgsize;
    attr->mq_curmsgs = wire.curmsgs;
    return 0;
}

/// @brief Set queue attributes; only `mq_flags` changes.
/// @satisfies POSIX-2024-FS-001-19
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
    victorios::sys::PosixMqAttr wire {};
    wire.flags   = newattr->mq_flags;
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    (void)victorios::libc::memCpy(shared->data, &wire, sizeof(wire));
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::MqSetAttr, static_cast<uint64_t>(d->serverId), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Map the shared backing futex page for a newly opened named semaphore.
/// @satisfies POSIX-2024-FS-001-19
static void mapNamedSemSharedPage(sem_t& sem, uint64_t serverId) noexcept
{
    victorios::ipc::IpcMessage infoRep {};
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
/// @satisfies POSIX-2024-FS-001-19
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
    victorios::ipc::IpcMessage rep {};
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
/// @satisfies POSIX-2024-FS-001-19
int sem_close(sem_t* sem)
{
    if (sem == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (sem->namedId < 0)
        return 0; // already closed: idempotent success for reopened handles
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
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
/// @satisfies POSIX-2024-FS-001-19
int sem_unlink(const char* name)
{
    victorios::libc::detail::IpcLockGuard lock;
    const size_t len = copyMqName(name);
    if (len == 0U) {
        errno = EINVAL;
        return -1;
    }
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::SemUnlink, static_cast<uint64_t>(len), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Named-semaphore wait routed through `posix.elf` (`cmd=1`).
/// @satisfies POSIX-2024-FS-001-20
int64_t namedSemWait(int namedId, bool nonblock) noexcept
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    return victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::PosixSemCtl, static_cast<uint64_t>(namedId), 1ULL, nonblock ? 1ULL : 0ULL, rep);
}

/// @brief Named-semaphore post routed through `posix.elf` (`cmd=2`).
/// @satisfies POSIX-2024-FS-001-20
int64_t namedSemPost(int namedId) noexcept
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    return victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::PosixSemCtl, static_cast<uint64_t>(namedId), 2ULL, 0ULL, rep);
}

/// @brief Named-semaphore value query routed through `posix.elf` (`cmd=3`).
/// @satisfies POSIX-2024-FS-001-20
int64_t namedSemGetValue(int namedId, int& out) noexcept
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::PosixSemCtl, static_cast<uint64_t>(namedId), 3ULL, 0ULL, rep);
    if (rc == 0LL)
        out = static_cast<int>(static_cast<int64_t>(rep.regs[1]));
    return rc;
}

} // namespace
