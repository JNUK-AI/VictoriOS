#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/sys/Credentials.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief POSIX named message queues and named semaphores managed by `posix.elf`.
namespace victorios::sys {

/// @brief Maximum concurrent named POSIX message queues.
inline constexpr size_t kMaxPosixMqs = 16U;

/// @brief Maximum messages physically queued per POSIX message queue.
inline constexpr size_t kMaxPosixMqDepth = 64U;

/// @brief Maximum payload bytes per POSIX message.
inline constexpr size_t kMaxPosixMqMsgBytes = 1024U;

/// @brief Ceiling accepted for the `mq_maxmsg` creation attribute.
inline constexpr int64_t kMaxPosixMqAttrMaxmsg = 1024LL;

/// @brief Ceiling accepted for the `mq_msgsize` creation attribute.
inline constexpr int64_t kMaxPosixMqAttrMsgsize = 1024LL;

/// @brief Maximum byte length of a POSIX named object name including null terminator.
inline constexpr size_t kMaxPosixNameLen = 64U;

/// @brief Open-flag access-mode bits selecting write-only access (`O_WRONLY`).
inline constexpr uint64_t kOflagAccessWriteOnly = 1ULL;
/// @brief Open-flag access-mode bits selecting read-write access (`O_RDWR`).
inline constexpr uint64_t kOflagAccessReadWrite = 2ULL;
/// @brief Open-flag bit truncating an existing shared memory object (`O_TRUNC`).
inline constexpr uint64_t kOflagTrunc = 0x200ULL;

/// @brief Compute the discretionary access control mask a `shm_open` oflag needs on an existing object.
/// @param oflag Open flags passed to `shm_open`.
/// @return `kAccessRead`, `kAccessWrite`, or both; `O_TRUNC` adds `kAccessWrite`.
constexpr uint32_t shmOpenAccessMask(uint64_t oflag) noexcept
{
    uint32_t mask = ((oflag & 3ULL) == kOflagAccessReadWrite)
        ? (kAccessRead | kAccessWrite)
        : (((oflag & 3ULL) == kOflagAccessWriteOnly) ? kAccessWrite : kAccessRead);
    if ((oflag & kOflagTrunc) != 0ULL)
        mask |= kAccessWrite;
    return mask;
}

/// @brief Access mask required to open an existing named semaphore; semaphores are always read-write.
inline constexpr uint32_t kSemOpenAccessMask = kAccessRead | kAccessWrite;

/// @brief One queued POSIX message with priority ordering.
struct PosixMqMsg {
    /// @brief True when this slot holds a queued message.
    bool used { false };
    /// @brief Message priority (`0` lowest, higher delivered first).
    uint32_t prio { 0U };
    /// @brief Payload byte length.
    size_t length { 0U };
    /// @brief Payload bytes.
    uint8_t data[kMaxPosixMqMsgBytes] { };
};

/// @brief Attributes of one named POSIX message queue (`struct mq_attr` wire form).
struct PosixMqAttr {
    /// @brief Queue flags (`O_NONBLOCK` bit).
    int64_t flags { 0LL };
    /// @brief Maximum queued message count (`mq_maxmsg`).
    int64_t maxmsg { 8LL };
    /// @brief Maximum message payload bytes (`mq_msgsize`).
    int64_t msgsize { static_cast<int64_t>(kMaxPosixMqMsgBytes) };
    /// @brief Current queued message count (`mq_curmsgs`).
    int64_t curmsgs { 0LL };
};

/// @brief State of one named POSIX message queue.
struct PosixMq {
    /// @brief True when the name slot is allocated.
    bool active { false };
    /// @brief True after `mq_unlink` while open descriptors remain.
    bool unlinked { false };
    /// @brief Open reference count from `mq_open` calls.
    uint32_t refs { 0U };
    /// @brief Monotonic allocation generation preventing stale-slot handle reuse.
    uint64_t generation { 0ULL };
    /// @brief Null-terminated queue name beginning with '/'.
    char name[kMaxPosixNameLen] { };
    /// @brief Unix permission mode bits (`0777`).
    uint32_t mode { 0x1A4U };
    /// @brief Owner effective user identifier recorded at creation.
    uint32_t uid { 0U };
    /// @brief Owner effective group identifier recorded at creation.
    uint32_t gid { 0U };
    /// @brief Queue attributes.
    PosixMqAttr attr { };
    /// @brief Ring of queued messages.
    PosixMqMsg msgs[kMaxPosixMqDepth] { };
    /// @brief True while a process is registered for `mq_notify` delivery.
    bool notifyRegistered { false };
    /// @brief True when a send to an empty queue armed the notification.
    bool notifyArmed { false };
    /// @brief Count of processes currently blocked in `mq_receive` on this queue.
    uint32_t waiters { 0U };
    /// @brief Process identifier registered for notification.
    int32_t notifyPid { 0 };
    /// @brief Signal number registered for notification.
    int32_t notifySig { 0 };
};

/// @brief Fixed-capacity registry of named POSIX message queues.
class PosixMqTable {
public:
    /// @brief Construct an empty table.
    constexpr PosixMqTable() noexcept = default;

    /// @brief Copy a null-terminated name into a fixed buffer.
    /// @param dst Destination buffer.
    /// @param cap Byte capacity of dst.
    /// @param src Source string.
    /// @return True when the name fit and was copied.
    static constexpr bool copyName(char* dst, size_t cap, const char* src) noexcept
    {
        if ((dst == nullptr) || (src == nullptr) || (cap == 0U))
            return false;
        size_t i = 0U;
        while ((src[i] != '\0') && (i + 1U < cap)) {
            dst[i] = src[i];
            ++i;
        }
        if (src[i] != '\0')
            return false;
        dst[i] = '\0';
        return true;
    }

    /// @brief Compare a stored name buffer against a string.
    /// @param stored Null-terminated stored name.
    /// @param want Candidate name.
    /// @return True when identical.
    static constexpr bool nameEquals(const char* stored, const char* want) noexcept
    {
        if ((stored == nullptr) || (want == nullptr))
            return false;
        size_t i = 0U;
        while ((stored[i] != '\0') && (want[i] != '\0')) {
            if (stored[i] != want[i])
                return false;
            ++i;
        }
        return stored[i] == want[i];
    }

    /// @brief Find a queue by name.
    /// @param name Null-terminated name beginning with '/'.
    /// @return Queue index, or -1 when missing.
    int32_t findByName(const char* name) const noexcept
    {
        if ((name == nullptr) || (name[0] != '/'))
            return -1;
        for (size_t i = 0U; i < kMaxPosixMqs; ++i) {
            if (m_queues[i].active && nameEquals(m_queues[i].name, name))
                return static_cast<int32_t>(i);
        }
        return -1;
    }

    /// @brief Parameters for creating or opening a POSIX message queue.
    struct OpenParams {
        /// @brief Queue name beginning with '/'.
        const char* name { nullptr };
        /// @brief True when `O_CREAT` allows creating a missing queue.
        bool create { false };
        /// @brief True when `O_EXCL` requires creation.
        bool excl { false };
        /// @brief Permission bits applied on creation.
        uint32_t mode { 0U };
        /// @brief Optional initial attributes applied on creation.
        const PosixMqAttr* attr { nullptr };
        /// @brief Optional caller credentials for ownership and `DAC` checks.
        const victorios::sys::ProcessCredentials* creds { nullptr };
        /// @brief Requested access bits when reopening an existing queue.
        uint32_t accessMask { 0U };
    };

    /// @brief Create or open a named queue.
    /// @param params Name, creation flags, attributes, credentials, and access mask.
    /// @return Queue index (>= 0), or negative errno.
    int64_t mqOpen(const OpenParams& params) noexcept
    {
        if ((params.name == nullptr) || (params.name[0] != '/'))
            return victorios::abi::kErrInvalidArg;
        const int32_t existing = findByName(params.name);
        if (existing >= 0)
            return openExistingMq(existing, params);
        if (!params.create)
            return victorios::abi::kErrNoEnt;
        return createNewMq(params);
    }

private:
    /// @brief Validate permissions and increment references on an existing message queue.
    /// @param existing Active queue index.
    /// @param params Open flags and caller credentials.
    /// @return Queue index (>= 0), or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t openExistingMq(int32_t existing, const OpenParams& params) noexcept
    {
        PosixMq& eq = m_queues[static_cast<size_t>(existing)];
        if (eq.unlinked)
            return victorios::abi::kErrNoEnt;
        if (params.create && params.excl)
            return victorios::abi::kErrExist;
        if ((params.creds != nullptr) && (params.accessMask != 0U)
            && !victorios::sys::checkFileAccess(*params.creds, eq.mode, eq.uid, eq.gid, params.accessMask)) {
            return victorios::abi::kErrPermission;
        }
        ++eq.refs;
        return existing;
    }

    /// @brief Validate creation attributes and allocate a fresh message queue slot.
    /// @param params Queue name, mode, attributes, and creator credentials.
    /// @return New queue index (>= 0), or negative errno.
    int64_t createNewMq(const OpenParams& params) noexcept
    {
        if (params.attr != nullptr) {
            if ((params.attr->maxmsg <= 0LL) || (params.attr->maxmsg > kMaxPosixMqAttrMaxmsg))
                return victorios::abi::kErrInvalidArg;
            if ((params.attr->msgsize <= 0LL) || (params.attr->msgsize > kMaxPosixMqAttrMsgsize))
                return victorios::abi::kErrInvalidArg;
        }
        for (size_t i = 0U; i < kMaxPosixMqs; ++i) {
            if (m_queues[i].active)
                continue;
            PosixMq& q = m_queues[i];
            q          = PosixMq { };
            if (!copyName(q.name, sizeof(q.name), params.name))
                return victorios::abi::kErrNameTooLong;
            q.active     = true;
            q.refs       = 1U;
            q.generation = m_nextGen++;
            q.mode       = params.mode & 0x1FFU;
            q.uid        = params.creds != nullptr ? params.creds->euid : 0U;
            q.gid        = params.creds != nullptr ? params.creds->egid : 0U;
            if (params.attr != nullptr) {
                q.attr.maxmsg  = params.attr->maxmsg;
                q.attr.msgsize = params.attr->msgsize;
                q.attr.flags   = params.attr->flags;
            }
            return static_cast<int64_t>(i);
        }
        return victorios::abi::kErrNoSpc;
    }

public:
    /// @brief Increment the open reference count of an active message queue on `fork()`.
    /// @param id Queue index.
    /// @param count Positive reference count increment.
    /// @return Zero on success, or negative errno on invalid or inactive queue.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t mqAddRef(int32_t id, uint32_t count = 1U) noexcept
    {
        if ((id < 0) || (static_cast<size_t>(id) >= kMaxPosixMqs) || (count == 0U))
            return victorios::abi::kErrInvalidArg;
        PosixMq& q = m_queues[static_cast<size_t>(id)];
        if (!q.active)
            return victorios::abi::kErrBadCap;
        if (q.refs > UINT32_MAX - count)
            return victorios::abi::kErrMFile;
        q.refs += count;
        return 0LL;
    }

    /// @brief Return the monotonic allocation generation of an active message queue.
    /// @param id Queue index.
    /// @return Non-zero generation when active, or zero when inactive.
    uint64_t mqGeneration(int32_t id) const noexcept
    {
        if ((id < 0) || (static_cast<size_t>(id) >= kMaxPosixMqs))
            return 0ULL;
        const PosixMq& q = m_queues[static_cast<size_t>(id)];
        return q.active ? q.generation : 0ULL;
    }

    /// @brief Decrement the open reference count and reclaim unlinked queues.
    /// @param id Queue index from mqOpen.
    /// @return Zero on success, or kErrInvalidArg.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t mqClose(int32_t id) noexcept
    {
        if ((id < 0) || (static_cast<size_t>(id) >= kMaxPosixMqs))
            return victorios::abi::kErrInvalidArg;
        PosixMq& q = m_queues[static_cast<size_t>(id)];
        if (!q.active)
            return victorios::abi::kErrInvalidArg;
        if (q.refs > 0U)
            --q.refs;
        // Closing the descriptor removes any notification registration.
        q.notifyRegistered = false;
        if (q.unlinked && (q.refs == 0U))
            q = PosixMq { };
        return 0LL;
    }

    /// @brief Register or clear asynchronous notification for a queue.
    /// @param id Queue index.
    /// @param pid Registering process identifier.
    /// @param sig Signal number to deliver (`SIGEV_SIGNAL`).
    /// @param enable True to register, false to deregister (`sevp == NULL`).
    /// @return Zero on success, kErrBusy when already registered, or kErrInvalidArg.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t mqNotify(int32_t id, int32_t pid, int32_t sig, bool enable) noexcept
    {
        if ((id < 0) || (static_cast<size_t>(id) >= kMaxPosixMqs))
            return victorios::abi::kErrInvalidArg;
        PosixMq& q = m_queues[static_cast<size_t>(id)];
        if (!q.active)
            return victorios::abi::kErrBadCap;
        if (!enable) {
            if (q.notifyRegistered && (pid != 0) && (q.notifyPid != pid))
                return victorios::abi::kErrBusy;
            q.notifyRegistered = false;
            q.notifyArmed      = false;
            return 0LL;
        }
        if (q.notifyRegistered)
            return victorios::abi::kErrBusy;
        q.notifyRegistered = true;
        q.notifyPid        = pid;
        q.notifySig        = sig;
        return 0LL;
    }

    /// @brief Consume a notification armed by a send to an empty queue.
    /// @param id Queue index.
    /// @param outPid Output registering process identifier.
    /// @param outSig Output signal number.
    /// @return True once when a notification is armed, false otherwise.
    /// @note Delivery removes the registration, per POSIX `mq_notify`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool takeNotify(int32_t id, int32_t& outPid, int32_t& outSig) noexcept
    {
        if ((id < 0) || (static_cast<size_t>(id) >= kMaxPosixMqs))
            return false;
        PosixMq& q = m_queues[static_cast<size_t>(id)];
        if (!q.active || !q.notifyArmed)
            return false;
        q.notifyArmed      = false;
        q.notifyRegistered = false;
        outPid             = q.notifyPid;
        outSig             = q.notifySig;
        return true;
    }

    /// @brief Remove a queue name; queued data dies when the last reference closes.
    /// @param name Queue name.
    /// @param creds Optional caller credentials for write `DAC` checks.
    /// @return Zero on success, `kErrNoEnt`, or `kErrPermission`.
    int64_t mqUnlink(const char* name, const victorios::sys::ProcessCredentials* creds = nullptr) noexcept
    {
        const int32_t id = findByName(name);
        if ((id < 0) || m_queues[static_cast<size_t>(id)].unlinked)
            return victorios::abi::kErrNoEnt;
        PosixMq& q = m_queues[static_cast<size_t>(id)];
        if ((creds != nullptr)
            && !victorios::sys::checkFileAccess(*creds, q.mode, q.uid, q.gid, victorios::sys::kAccessWrite))
            return victorios::abi::kErrPermission;
        q.unlinked = true;
        if (q.refs == 0U)
            q = PosixMq { };
        return 0LL;
    }

    /// @brief Insert a message ordered by descending priority.
    /// @param id Queue index.
    /// @param prio Message priority.
    /// @param data Payload bytes.
    /// @param len Payload length.
    /// @return Zero on success, or kErrAgain when full / `kErrNoSpc` when oversized.
    int64_t mqSend(int32_t id, uint32_t prio, const uint8_t* data, size_t len) noexcept
    {
        if ((id < 0) || (static_cast<size_t>(id) >= kMaxPosixMqs) || (data == nullptr))
            return victorios::abi::kErrInvalidArg;
        PosixMq& q = m_queues[static_cast<size_t>(id)];
        if (!q.active)
            return victorios::abi::kErrBadCap;
        if (static_cast<int64_t>(len) > q.attr.msgsize)
            return victorios::abi::kErrMsgSize;
        size_t count          = 0U;
        const size_t freeSlot = findFreeMsgSlot(q, count);
        if ((static_cast<int64_t>(count) >= q.attr.maxmsg) || (freeSlot == kMaxPosixMqDepth))
            return victorios::abi::kErrAgain;
        // A send to an empty queue arms the registered notification, unless a
        // process is blocked in mq_receive (the message goes straight to it).
        if ((count == 0U) && q.notifyRegistered && (q.waiters == 0U))
            q.notifyArmed = true;
        // Receive always picks the highest priority first, so any free slot works.
        q.msgs[freeSlot]        = PosixMqMsg { };
        q.msgs[freeSlot].used   = true;
        q.msgs[freeSlot].prio   = prio;
        q.msgs[freeSlot].length = len;
        for (size_t i = 0U; i < len; ++i)
            q.msgs[freeSlot].data[i] = data[i];
        q.attr.curmsgs = static_cast<int64_t>(count + 1U);
        return 0LL;
    }

    /// @brief Remove and return the highest-priority message.
    /// @param id Queue index.
    /// @param outBuf Destination payload buffer.
    /// @param outCap Capacity of outBuf.
    /// @param outLen Output payload length.
    /// @param outPrio Output message priority.
    /// @return Zero on success, kErrAgain when empty, or kErrMsgSize when outCap is too small.
    int64_t mqRecv(int32_t id, uint8_t* outBuf, size_t outCap, size_t& outLen, uint32_t& outPrio) noexcept
    {
        outLen  = 0U;
        outPrio = 0U;
        if ((id < 0) || (static_cast<size_t>(id) >= kMaxPosixMqs) || (outBuf == nullptr))
            return victorios::abi::kErrInvalidArg;
        PosixMq& q = m_queues[static_cast<size_t>(id)];
        if (!q.active)
            return victorios::abi::kErrBadCap;
        const size_t best = findHighestPrioMsg(q);
        if (best == kMaxPosixMqDepth)
            return victorios::abi::kErrAgain;
        // POSIX: msg_len smaller than the queue's mq_msgsize fails with EMSGSIZE.
        if ((outCap < static_cast<size_t>(q.attr.msgsize)) || (q.msgs[best].length > outCap))
            return victorios::abi::kErrMsgSize;
        outLen  = q.msgs[best].length;
        outPrio = q.msgs[best].prio;
        for (size_t i = 0U; i < outLen; ++i)
            outBuf[i] = q.msgs[best].data[i];
        q.msgs[best]   = PosixMqMsg { };
        q.attr.curmsgs = static_cast<int64_t>(countQueuedMsgs(q));
        return 0LL;
    }

private:
    /// @brief Count active messages and locate the first free slot in `q`.
    /// @param q Queue to scan.
    /// @param outCount Output count of occupied message slots.
    /// @return Index of the first free slot, or `kMaxPosixMqDepth` when full.
    static size_t findFreeMsgSlot(const PosixMq& q, size_t& outCount) noexcept
    {
        outCount        = 0U;
        size_t freeSlot = kMaxPosixMqDepth;
        for (size_t i = 0U; i < kMaxPosixMqDepth; ++i) {
            if (q.msgs[i].used)
                ++outCount;
            else if (freeSlot == kMaxPosixMqDepth)
                freeSlot = i;
        }
        return freeSlot;
    }

    /// @brief Locate the occupied slot carrying the highest message priority in `q`.
    /// @param q Queue to scan.
    /// @return Slot index, or `kMaxPosixMqDepth` when the queue is empty.
    static size_t findHighestPrioMsg(const PosixMq& q) noexcept
    {
        size_t best = kMaxPosixMqDepth;
        for (size_t i = 0U; i < kMaxPosixMqDepth; ++i) {
            if (!q.msgs[i].used)
                continue;
            if ((best == kMaxPosixMqDepth) || (q.msgs[i].prio > q.msgs[best].prio))
                best = i;
        }
        return best;
    }

    /// @brief Count occupied message slots in `q`.
    /// @param q Queue to scan.
    /// @return Number of queued messages.
    static size_t countQueuedMsgs(const PosixMq& q) noexcept
    {
        size_t count = 0U;
        for (size_t i = 0U; i < kMaxPosixMqDepth; ++i) {
            if (q.msgs[i].used)
                ++count;
        }
        return count;
    }

public:
    /// @brief Adjust the count of processes blocked in `mq_receive` on a queue.
    /// @param id Queue index.
    /// @param delta Positive to register a waiter, negative to release one.
    /// @return Zero on success, or kErrInvalidArg.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t mqWaiter(int32_t id, int64_t delta) noexcept
    {
        if ((id < 0) || (static_cast<size_t>(id) >= kMaxPosixMqs))
            return victorios::abi::kErrInvalidArg;
        PosixMq& q = m_queues[static_cast<size_t>(id)];
        if (!q.active)
            return victorios::abi::kErrBadCap;
        if (delta >= 0LL) {
            const uint64_t add  = static_cast<uint64_t>(delta);
            const uint64_t room = static_cast<uint64_t>(UINT32_MAX - q.waiters);
            q.waiters           = add < room ? (q.waiters + static_cast<uint32_t>(add)) : UINT32_MAX;
        } else {
            // else: intentionally unhandled
            const uint64_t sub = static_cast<uint64_t>(-(delta + 1LL)) + 1ULL;
            q.waiters          = sub < static_cast<uint64_t>(q.waiters) ? (q.waiters - static_cast<uint32_t>(sub)) : 0U;
        }
        return 0LL;
    }

    /// @brief Query queue attributes.
    /// @param id Queue index.
    /// @param out Output attributes.
    /// @return Zero on success, or kErrInvalidArg.
    int64_t mqGetAttr(int32_t id, PosixMqAttr& out) const noexcept
    {
        if ((id < 0) || (static_cast<size_t>(id) >= kMaxPosixMqs))
            return victorios::abi::kErrInvalidArg;
        const PosixMq& q = m_queues[static_cast<size_t>(id)];
        if (!q.active)
            return victorios::abi::kErrBadCap;
        out = q.attr;
        return 0LL;
    }

    /// @brief Update queue flags only (POSIX allows only `mq_flags` changes).
    /// @param id Queue index.
    /// @param flags New flags (`O_NONBLOCK` bit).
    /// @return Zero on success, or kErrInvalidArg.
    int64_t mqSetAttr(int32_t id, int64_t flags) noexcept
    {
        if ((id < 0) || (static_cast<size_t>(id) >= kMaxPosixMqs))
            return victorios::abi::kErrInvalidArg;
        PosixMq& q = m_queues[static_cast<size_t>(id)];
        if (!q.active)
            return victorios::abi::kErrBadCap;
        q.attr.flags = flags;
        return 0LL;
    }

    /// @brief Check whether a queue is active.
    /// @param id Queue index.
    /// @return True when active.
    bool isActive(int32_t id) const noexcept
    {
        return (id >= 0) && (static_cast<size_t>(id) < kMaxPosixMqs) && m_queues[static_cast<size_t>(id)].active;
    }

private:
    /// @brief Fixed pool of named message queues.
    PosixMq m_queues[kMaxPosixMqs] { };
    /// @brief Monotonic generation counter assigned to newly created queues.
    uint64_t m_nextGen { 1ULL };
};

/// @brief Maximum concurrent named POSIX semaphores.
inline constexpr size_t kMaxPosixSems = 16U;

/// @brief State of one named POSIX semaphore.
struct PosixSem {
    /// @brief True when the name slot is allocated.
    bool active { false };
    /// @brief True after `sem_unlink` while open handles remain.
    bool unlinked { false };
    /// @brief Open reference count.
    uint32_t refs { 0U };
    /// @brief Monotonic allocation generation preventing stale-slot handle reuse.
    uint64_t generation { 0ULL };
    /// @brief Null-terminated semaphore name beginning with '/'.
    char name[kMaxPosixNameLen] { };
    /// @brief Unix permission mode bits (`0777`).
    uint32_t mode { 0x1A4U };
    /// @brief Owner user identifier of the creator.
    uint32_t uid { 0U };
    /// @brief Owner group identifier of the creator.
    uint32_t gid { 0U };
    /// @brief Current permit count.
    int32_t value { 0 };
    /// @brief Maximum permit count (`SEM_VALUE_MAX` cap).
    int32_t maxValue { 32767 };
    /// @brief Virtual address of the shared backing page inside `posix.elf` (zero when not allocated).
    uint64_t virtBacking { 0ULL };
};

/// @brief Fixed-capacity registry of named POSIX semaphores.
class PosixSemTable {
public:
    /// @brief Construct an empty table.
    constexpr PosixSemTable() noexcept = default;

    /// @brief Find a semaphore by name.
    /// @param name Null-terminated name beginning with '/'.
    /// @return Semaphore index, or -1 when missing.
    int32_t findByName(const char* name) const noexcept
    {
        if ((name == nullptr) || (name[0] != '/'))
            return -1;
        for (size_t i = 0U; i < kMaxPosixSems; ++i) {
            if (m_sems[i].active && !m_sems[i].unlinked && PosixMqTable::nameEquals(m_sems[i].name, name))
                return static_cast<int32_t>(i);
        }
        return -1;
    }

    /// @brief Parameters for creating or opening a POSIX named semaphore.
    struct OpenParams {
        /// @brief Semaphore name beginning with '/'.
        const char* name { nullptr };
        /// @brief True when `O_CREAT` allows creation.
        bool create { false };
        /// @brief True when `O_EXCL` requires creation.
        bool excl { false };
        /// @brief Permission bits applied on creation.
        uint32_t mode { 0U };
        /// @brief Initial permit count applied on creation.
        uint32_t value { 0U };
        /// @brief Optional caller credentials for discretionary access control.
        const victorios::sys::ProcessCredentials* creds { nullptr };
        /// @brief Requested access bits when reopening an existing semaphore.
        uint32_t accessMask { 0U };
    };

    /// @brief Create or open a named semaphore.
    /// @param params Name, creation flags, initial value, credentials, and access mask.
    /// @return Semaphore index (>= 0), or negative errno.
    int64_t semOpen(const OpenParams& params) noexcept
    {
        if ((params.name == nullptr) || (params.name[0] != '/'))
            return victorios::abi::kErrInvalidArg;
        const int32_t existing = findByName(params.name);
        if (existing >= 0)
            return openExistingSem(existing, params);
        if (!params.create)
            return victorios::abi::kErrNoEnt;
        return createNewSem(params);
    }

private:
    /// @brief Validate permissions and increment references on an existing semaphore.
    /// @param existing Active semaphore index.
    /// @param params Open flags and caller credentials.
    /// @return Semaphore index (>= 0), or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t openExistingSem(int32_t existing, const OpenParams& params) noexcept
    {
        if (params.create && params.excl)
            return victorios::abi::kErrExist;
        PosixSem& es = m_sems[static_cast<size_t>(existing)];
        if ((params.creds != nullptr) && (params.accessMask != 0U)
            && !victorios::sys::checkFileAccess(*params.creds, es.mode, es.uid, es.gid, params.accessMask)) {
            return victorios::abi::kErrPermission;
        }
        ++es.refs;
        return existing;
    }

    /// @brief Validate initial value and allocate a fresh named semaphore slot.
    /// @param params Semaphore name, mode, initial value, and creator credentials.
    /// @return New semaphore index (>= 0), or negative errno.
    int64_t createNewSem(const OpenParams& params) noexcept
    {
        if (params.value > 32767U)
            return victorios::abi::kErrInvalidArg;
        for (size_t i = 0U; i < kMaxPosixSems; ++i) {
            if (m_sems[i].active)
                continue;
            PosixSem& s = m_sems[i];
            s           = PosixSem { };
            if (!PosixMqTable::copyName(s.name, sizeof(s.name), params.name))
                return victorios::abi::kErrNameTooLong;
            s.active     = true;
            s.refs       = 1U;
            s.generation = m_nextGen++;
            s.mode       = params.mode & 0x1FFU;
            s.uid        = params.creds != nullptr ? params.creds->euid : 0U;
            s.gid        = params.creds != nullptr ? params.creds->egid : 0U;
            s.value      = static_cast<int32_t>(params.value);
            return static_cast<int64_t>(i);
        }
        return victorios::abi::kErrNoSpc;
    }

    /// @brief Convert a non-zero backing virtual address to a mutable atomic word pointer.
    /// @param virtBacking Shared page virtual address, or zero.
    /// @return Mutable 32-bit word pointer, or nullptr when unbacked.
    static int32_t* backingWordPtr(uint64_t virtBacking) noexcept
    {
        if (virtBacking == 0ULL)
            return nullptr;
        return __builtin_bit_cast(int32_t*, static_cast<uintptr_t>(virtBacking));
    }

    /// @brief Convert a non-zero backing virtual address to a read-only atomic word pointer.
    /// @param virtBacking Shared page virtual address, or zero.
    /// @return Constant 32-bit word pointer, or nullptr when unbacked.
    static const int32_t* backingWordConstPtr(uint64_t virtBacking) noexcept
    {
        if (virtBacking == 0ULL)
            return nullptr;
        return __builtin_bit_cast(const int32_t*, static_cast<uintptr_t>(virtBacking));
    }

public:
    /// @brief Increment the open reference count of an active semaphore on `fork()`.
    /// @param id Semaphore index.
    /// @param count Positive reference count increment.
    /// @return Zero on success, or negative errno on invalid or inactive semaphore.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t semAddRef(int32_t id, uint32_t count = 1U) noexcept
    {
        if ((id < 0) || (static_cast<size_t>(id) >= kMaxPosixSems) || (count == 0U))
            return victorios::abi::kErrInvalidArg;
        PosixSem& s = m_sems[static_cast<size_t>(id)];
        if (!s.active)
            return victorios::abi::kErrBadCap;
        if (s.refs > UINT32_MAX - count)
            return victorios::abi::kErrMFile;
        s.refs += count;
        return 0LL;
    }

    /// @brief Return the monotonic allocation generation of an active semaphore.
    /// @param id Semaphore index.
    /// @return Non-zero generation when active, or zero when inactive.
    uint64_t semGeneration(int32_t id) const noexcept
    {
        if ((id < 0) || (static_cast<size_t>(id) >= kMaxPosixSems))
            return 0ULL;
        const PosixSem& s = m_sems[static_cast<size_t>(id)];
        return s.active ? s.generation : 0ULL;
    }

    /// @brief Check whether a semaphore slot is active.
    /// @param id Semaphore index.
    /// @return True when active.
    bool isActive(int32_t id) const noexcept
    {
        return (id >= 0) && (static_cast<size_t>(id) < kMaxPosixSems) && m_sems[static_cast<size_t>(id)].active;
    }

    /// @brief Decrement the open reference count and reclaim unlinked semaphores.
    /// @param id Semaphore index.
    /// @return Zero on success, or kErrInvalidArg.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t semClose(int32_t id) noexcept
    {
        if ((id < 0) || (static_cast<size_t>(id) >= kMaxPosixSems))
            return victorios::abi::kErrInvalidArg;
        PosixSem& s = m_sems[static_cast<size_t>(id)];
        if (!s.active)
            return victorios::abi::kErrInvalidArg;
        if (s.refs > 0U)
            --s.refs;
        if (s.unlinked && (s.refs == 0U))
            s = PosixSem { };
        return 0LL;
    }

    /// @brief Remove a semaphore name.
    /// @param name Semaphore name beginning with '/'.
    /// @param creds Optional caller credentials for the write-permission check.
    /// @return Zero on success, or kErrNoEnt / kErrPermission.
    int64_t semUnlink(const char* name, const victorios::sys::ProcessCredentials* creds = nullptr) noexcept
    {
        const int32_t id = findByName(name);
        if ((id < 0) || m_sems[static_cast<size_t>(id)].unlinked)
            return victorios::abi::kErrNoEnt;
        PosixSem& s = m_sems[static_cast<size_t>(id)];
        // DAC: unlinking requires write permission on the semaphore.
        if ((creds != nullptr)
            && !victorios::sys::checkFileAccess(*creds, s.mode, s.uid, s.gid, victorios::sys::kAccessWrite))
            return victorios::abi::kErrPermission;
        s.unlinked = true;
        if (s.refs == 0U)
            s = PosixSem { };
        return 0LL;
    }

    /// @brief Wait (decrement) a semaphore, optionally with a relative timeout.
    /// @param id Semaphore index.
    /// @param timeoutSec Relative timeout seconds, or negative for infinite.
    /// @param nonblock True to fail with kErrAgain instead of blocking.
    /// @return Zero on success, kErrAgain when non-blocking and zero, kErrInvalidArg on bad id.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via atomic builtin
    int64_t semWait(int32_t id, int64_t timeoutSec, bool nonblock) noexcept
    {
        if ((id < 0) || (static_cast<size_t>(id) >= kMaxPosixSems))
            return victorios::abi::kErrInvalidArg;
        PosixSem& s = m_sems[static_cast<size_t>(id)];
        if (!s.active)
            return victorios::abi::kErrBadCap;
        // With a shared backing page, the page value word is authoritative.
        int32_t* pageWord = backingWordPtr(s.virtBacking);
        if (pageWord != nullptr) {
            int32_t cur = __atomic_load_n(pageWord, __ATOMIC_ACQUIRE);
            while (cur > 0) {
                if (__atomic_compare_exchange_n(pageWord, &cur, cur - 1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
                    return 0LL;
            }
        } else if (s.value > 0) {
            --s.value;
            return 0LL;
        }
        // else: intentionally unhandled
        if (nonblock || (timeoutSec == 0LL))
            return victorios::abi::kErrAgain;
        // The single-threaded server cannot sleep here; callers retry client-side.
        return victorios::abi::kErrAgain;
    }

    /// @brief Post (increment) a semaphore.
    /// @param id Semaphore index.
    /// @return Zero on success, or kErrInvalidArg / kErrRange on overflow.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via atomic builtin
    int64_t semPost(int32_t id) noexcept
    {
        if ((id < 0) || (static_cast<size_t>(id) >= kMaxPosixSems))
            return victorios::abi::kErrInvalidArg;
        PosixSem& s = m_sems[static_cast<size_t>(id)];
        if (!s.active)
            return victorios::abi::kErrBadCap;
        int32_t* pageWord = backingWordPtr(s.virtBacking);
        if (pageWord != nullptr) {
            int32_t cur = __atomic_load_n(pageWord, __ATOMIC_ACQUIRE);
            for (;;) {
                if (cur >= s.maxValue)
                    return victorios::abi::kErrRange;
                if (__atomic_compare_exchange_n(pageWord, &cur, cur + 1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
                    return 0LL;
            }
        }
        if (s.value >= s.maxValue)
            return victorios::abi::kErrRange;
        ++s.value;
        return 0LL;
    }

    /// @brief Query the current permit count.
    /// @param id Semaphore index.
    /// @param out Output value.
    /// @return Zero on success, or kErrInvalidArg.
    int64_t semGetValue(int32_t id, int32_t& out) const noexcept
    {
        if ((id < 0) || (static_cast<size_t>(id) >= kMaxPosixSems))
            return victorios::abi::kErrInvalidArg;
        const PosixSem& s = m_sems[static_cast<size_t>(id)];
        if (!s.active)
            return victorios::abi::kErrBadCap;
        const int32_t* pageWord = backingWordConstPtr(s.virtBacking);
        out                     = pageWord != nullptr ? __atomic_load_n(pageWord, __ATOMIC_ACQUIRE) : s.value;
        return 0LL;
    }

    /// @brief Return the shared backing page virtual address of a semaphore.
    /// @param id Semaphore index.
    /// @return Backing virtual address inside `posix.elf`, or zero.
    uint64_t semBacking(int32_t id) const noexcept
    {
        if ((id < 0) || (static_cast<size_t>(id) >= kMaxPosixSems))
            return 0ULL;
        return m_sems[static_cast<size_t>(id)].virtBacking;
    }

    /// @brief Attach a shared backing page to a semaphore and initialise its value.
    /// @param id Semaphore index.
    /// @param virtBacking Shared page virtual address inside `posix.elf`.
    /// @param initialValue Initial permit count written into the shared page.
    /// @return Zero on success, or kErrInvalidArg.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t semAttachBacking(int32_t id, uint64_t virtBacking, int32_t initialValue) noexcept
    {
        if ((id < 0) || (static_cast<size_t>(id) >= kMaxPosixSems) || (virtBacking == 0ULL))
            return victorios::abi::kErrInvalidArg;
        PosixSem& s = m_sems[static_cast<size_t>(id)];
        if (!s.active)
            return victorios::abi::kErrBadCap;
        s.virtBacking = virtBacking;
        s.value       = initialValue;
        return 0LL;
    }

private:
    /// @brief Fixed pool of named semaphores.
    PosixSem m_sems[kMaxPosixSems] { };
    /// @brief Monotonic generation counter assigned to newly created semaphores.
    uint64_t m_nextGen { 1ULL };
};

} // namespace victorios::sys
