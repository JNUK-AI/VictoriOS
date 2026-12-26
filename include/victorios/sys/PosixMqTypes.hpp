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
/// @satisfies VICTORIOS-SRV-POSIX-001-18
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
/// @satisfies VICTORIOS-SRV-POSIX-001-18
struct PosixMqMsg {
    /// @brief True when this slot holds a queued message.
    bool used { false };
    /// @brief Message priority (`0` lowest, higher delivered first).
    uint32_t prio { 0U };
    /// @brief Payload byte length.
    size_t length { 0U };
    /// @brief Payload bytes.
    uint8_t data[kMaxPosixMqMsgBytes] {};
};

/// @brief Attributes of one named POSIX message queue (`struct mq_attr` wire form).
/// @satisfies VICTORIOS-SRV-POSIX-001-18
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
/// @satisfies VICTORIOS-SRV-POSIX-001-18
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
    char name[kMaxPosixNameLen] {};
    /// @brief Unix permission mode bits (`0777`).
    uint32_t mode { 0x1A4U };
    /// @brief Owner effective user identifier recorded at creation.
    uint32_t uid { 0U };
    /// @brief Owner effective group identifier recorded at creation.
    uint32_t gid { 0U };
    /// @brief Queue attributes.
    PosixMqAttr attr {};
    /// @brief Ring of queued messages.
    PosixMqMsg msgs[kMaxPosixMqDepth] {};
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

/// @brief Maximum concurrent named POSIX semaphores.
inline constexpr size_t kMaxPosixSems = 16U;

/// @brief State of one named POSIX semaphore.
/// @satisfies VICTORIOS-SRV-POSIX-001-18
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
    char name[kMaxPosixNameLen] {};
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

} // namespace victorios::sys
