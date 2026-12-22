#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/sys/Credentials.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::sys {

/// @brief Maximum concurrent System V message queues managed by SysvIpcTable.
inline constexpr size_t kMaxSysvQueues = 8U;

/// @brief Maximum queued messages held per System V message queue.
inline constexpr size_t kMaxSysvQueueDepth = 8U;

/// @brief Maximum payload byte size per System V message.
inline constexpr size_t kMaxSysvMsgBytes = 256U;

/// @brief Maximum concurrent System V semaphore sets managed by SysvIpcTable.
inline constexpr size_t kMaxSysvSemSets = 8U;

/// @brief Maximum semaphores stored per System V semaphore set.
inline constexpr size_t kMaxSysvSemCount = 8U;

/// @brief Maximum concurrent System V shared memory segments managed by SysvIpcTable.
inline constexpr size_t kMaxSysvShmSegs = 8U;

/// @brief System V creation flag allocating a key when missing (`IPC_CREAT`).
inline constexpr int32_t kIpcCreat = 01000;

/// @brief System V creation flag failing when `key` exists (`IPC_EXCL`).
inline constexpr int32_t kIpcExcl = 02000;

/// @brief System V non-blocking operation flag (`IPC_NOWAIT`).
inline constexpr int32_t kIpcNowait = 04000;

/// @brief System V control command removing an object (`IPC_RMID`).
inline constexpr int32_t kIpcRmid = 0;

/// @brief System V control command updating permissions (`IPC_SET`).
inline constexpr int32_t kIpcSet = 1;

/// @brief System V control command querying metadata (`IPC_STAT`).
inline constexpr int32_t kIpcStat = 2;

/// @brief System V semaphore command reading last modifier Process Identifier (PID) (`GETPID`).
inline constexpr int32_t kSemGetPid = 11;

/// @brief System V semaphore command reading one semaphore value (`GETVAL`).
inline constexpr int32_t kSemGetVal = 12;

/// @brief System V semaphore command reading wait-for-greater count (`GETNCNT`).
inline constexpr int32_t kSemGetNcnt = 14;

/// @brief System V semaphore command reading wait-for-zero count (`GETZCNT`).
inline constexpr int32_t kSemGetZcnt = 15;

/// @brief System V semaphore command setting one semaphore value (`SETVAL`).
inline constexpr int32_t kSemSetVal = 16;

/// @brief Internal attach command used by `shmat`.
inline constexpr int32_t kShmAttach = 100;

/// @brief Internal detach command used by `shmdt`.
inline constexpr int32_t kShmDetach = 101;

/// @brief Single queued System V message entry.
struct SysvMsgSlot {
    /// @brief Positive message type field (`mtype`), or zero when empty.
    int64_t mtype { 0LL };
    /// @brief Byte length of the payload stored in `data`.
    size_t length { 0U };
    /// @brief Raw message byte payload.
    uint8_t data[kMaxSysvMsgBytes] { };
};

/// @brief Fixed-capacity System V message queue state.
struct SysvMsgQueue {
    /// @brief Active allocation flag.
    bool active { false };
    /// @brief System V Inter-Process Communication (IPC) key associated with this queue.
    int32_t key { 0 };
    /// @brief Unix permission mode bits (`0777`).
    uint32_t mode { 0644U };
    /// @brief Owner effective user identifier recorded at creation.
    uint32_t uid { 0U };
    /// @brief Owner effective group identifier recorded at creation.
    uint32_t gid { 0U };
    /// @brief Queue capacity limit in bytes (`msg_qbytes`).
    uint64_t qbytes { kMaxSysvQueueDepth * kMaxSysvMsgBytes };
    /// @brief Timestamp of last `msgsnd`.
    int64_t stime { 0LL };
    /// @brief Timestamp of last `msgrcv`.
    int64_t rtime { 0LL };
    /// @brief Timestamp of creation or last `IPC_SET`.
    int64_t ctime { 0LL };
    /// @brief Last process identifier that called `msgsnd`.
    int32_t lspid { 0 };
    /// @brief Last process identifier that called `msgrcv`.
    int32_t lrpid { 0 };
    /// @brief Count of currently queued messages.
    size_t qnum { 0U };
    /// @brief Total payload bytes currently queued.
    uint64_t cbytes { 0ULL };
    /// @brief Circular array of queued messages.
    SysvMsgSlot slots[kMaxSysvQueueDepth] { };
};

/// @brief Fixed-capacity System V semaphore set state.
struct SysvSemSet {
    /// @brief Active allocation flag.
    bool active { false };
    /// @brief System V IPC key.
    int32_t key { 0 };
    /// @brief Unix permission mode bits (`0777`).
    uint32_t mode { 0644U };
    /// @brief Owner effective user identifier recorded at creation.
    uint32_t uid { 0U };
    /// @brief Owner effective group identifier recorded at creation.
    uint32_t gid { 0U };
    /// @brief Count of semaphores in this set.
    uint16_t nsems { 0U };
    /// @brief Timestamp of last `semop`.
    int64_t otime { 0LL };
    /// @brief Timestamp of creation or last `IPC_SET`.
    int64_t ctime { 0LL };
    /// @brief Semaphore integer values.
    int32_t values[kMaxSysvSemCount] { };
    /// @brief Last modifier process identifier per semaphore.
    int32_t lastPid[kMaxSysvSemCount] { };
    /// @brief Wait-for-greater-than-zero waiter count per semaphore (`GETNCNT`).
    uint16_t ncnt[kMaxSysvSemCount] { };
    /// @brief Wait-for-zero waiter count per semaphore (`GETZCNT`).
    uint16_t zcnt[kMaxSysvSemCount] { };
};

/// @brief System V shared memory segment metadata record.
struct SysvShmSeg {
    /// @brief Active allocation flag.
    bool active { false };
    /// @brief System V IPC key.
    int32_t key { 0 };
    /// @brief Unix permission mode bits (`0777`).
    uint32_t mode { 0644U };
    /// @brief Owner effective user identifier recorded at creation.
    uint32_t uid { 0U };
    /// @brief Owner effective group identifier recorded at creation.
    uint32_t gid { 0U };
    /// @brief Segment byte length.
    uint64_t sizeBytes { 0ULL };
    /// @brief Creator process identifier.
    int32_t cpid { 0 };
    /// @brief Last attach or detach process identifier.
    int32_t lpid { 0 };
    /// @brief Active attachment count.
    uint64_t nattch { 0ULL };
    /// @brief Last attach timestamp.
    int64_t atime { 0LL };
    /// @brief Last detach timestamp.
    int64_t dtime { 0LL };
    /// @brief Creation or last control timestamp.
    int64_t ctime { 0LL };
    /// @brief Physical base of the shared backing frames, or zero when none.
    uint64_t physBase { 0ULL };
    /// @brief Virtual address of the backing mapping inside the posix server.
    uint64_t virtBacking { 0ULL };
};

/// @brief Freestanding System V IPC registry managing message queues, semaphores, and shared memory metadata.
class SysvIpcTable {
public:
    /// @brief Construct an empty SysvIpcTable.
    constexpr SysvIpcTable() noexcept = default;

    /// @brief Reset all message queues, semaphore sets, and shared memory segments.
    constexpr void reset() noexcept
    {
        for (size_t i = 0U; i < kMaxSysvQueues; ++i)
            m_queues[i] = SysvMsgQueue { };
        for (size_t i = 0U; i < kMaxSysvSemSets; ++i)
            m_sems[i] = SysvSemSet { };
        for (size_t i = 0U; i < kMaxSysvShmSegs; ++i)
            m_shms[i] = SysvShmSeg { };
    }

    /// @brief Create or look up a System V message queue identifier.
    /// @param key System V key (`0` for `IPC_PRIVATE`).
    /// @param flags Permission bits combined with `kIpcCreat` / `kIpcExcl`.
    /// @param nowSec Current monotonic epoch second.
    /// @param creds Optional caller credentials for ownership and `DAC` checks.
    /// @return Queue identifier `[0..kMaxSysvQueues - 1]`, or negative errno.
    int64_t msgget(int32_t key, int32_t flags, int64_t nowSec,
        const ProcessCredentials* creds = nullptr) noexcept
    {
        if (key != 0) {
            for (size_t i = 0U; i < kMaxSysvQueues; ++i) {
                if (m_queues[i].active && m_queues[i].key == key) {
                    if ((flags & (kIpcCreat | kIpcExcl)) == (kIpcCreat | kIpcExcl))
                        return victorios::abi::kErrExist;
                    if (creds != nullptr) {
                        const uint32_t need = ipcAccessMaskFromFlags(flags);
                        if (need != 0U
                            && !checkFileAccess(*creds, m_queues[i].mode, m_queues[i].uid,
                                m_queues[i].gid, need))
                            return victorios::abi::kErrPermission;
                    }
                    return static_cast<int64_t>(i);
                }
            }
            if ((flags & kIpcCreat) == 0)
                return victorios::abi::kErrNoEnt;
        }
        for (size_t i = 0U; i < kMaxSysvQueues; ++i) {
            if (!m_queues[i].active) {
                m_queues[i] = SysvMsgQueue { };
                m_queues[i].active = true;
                m_queues[i].key = key;
                m_queues[i].mode = static_cast<uint32_t>(flags) & 0777U;
                m_queues[i].uid = creds != nullptr ? creds->euid : 0U;
                m_queues[i].gid = creds != nullptr ? creds->egid : 0U;
                m_queues[i].ctime = nowSec;
                return static_cast<int64_t>(i);
            }
        }
        return victorios::abi::kErrNoSpc;
    }

    /// @brief Enqueue a message onto queue `msqid`.
    /// @param msqid Queue identifier returned by msgget().
    /// @param mtype Positive message type.
    /// @param payload Source payload bytes.
    /// @param length Byte length of payload.
    /// @param callerPid Calling process identifier.
    /// @param nowSec Current monotonic epoch second.
    /// @param creds Optional caller credentials for write `DAC` checks.
    /// @return Zero on success, or negative errno.
    int64_t msgsnd(int32_t msqid, int64_t mtype, const uint8_t* payload, size_t length,
        int32_t callerPid, int64_t nowSec,
        const ProcessCredentials* creds = nullptr) noexcept
    {
        if (msqid < 0 || static_cast<size_t>(msqid) >= kMaxSysvQueues
            || !m_queues[static_cast<size_t>(msqid)].active)
            return victorios::abi::kErrInvalidArg;
        if (mtype <= 0LL || length > kMaxSysvMsgBytes || (length > 0U && payload == nullptr))
            return victorios::abi::kErrInvalidArg;

        SysvMsgQueue& q = m_queues[static_cast<size_t>(msqid)];
        if (creds != nullptr && !checkFileAccess(*creds, q.mode, q.uid, q.gid, kAccessWrite))
            return victorios::abi::kErrPermission;
        if (q.qnum >= kMaxSysvQueueDepth)
            return victorios::abi::kErrAgain;

        SysvMsgSlot& slot = q.slots[q.qnum++];
        slot.mtype = mtype;
        slot.length = length;
        for (size_t i = 0U; i < length; ++i)
            slot.data[i] = payload[i];
        q.cbytes += static_cast<uint64_t>(length);
        q.lspid = callerPid;
        q.stime = nowSec;
        return 0LL;
    }

    /// @brief Dequeue a matching message from queue `msqid`.
    /// @param msqid Queue identifier returned by msgget().
    /// @param msgtyp Message type selector (`0` any, `> 0` exact, `< 0` <= `|msgtyp|`).
    /// @param outType Output message type.
    /// @param outPayload Destination byte buffer.
    /// @param maxBytes Capacity of `outPayload`.
    /// @param callerPid Calling process identifier.
    /// @param nowSec Current monotonic epoch second.
    /// @param creds Optional caller credentials for read `DAC` checks.
    /// @param allowTruncate True (`MSG_NOERROR`) to truncate oversized payloads to `maxBytes`.
    /// @return Received payload byte count, or negative errno.
    int64_t msgrcv(int32_t msqid, int64_t msgtyp, int64_t& outType, uint8_t* outPayload,
        size_t maxBytes, int32_t callerPid, int64_t nowSec,
        const ProcessCredentials* creds = nullptr, bool allowTruncate = false) noexcept
    {
        if (msqid < 0 || static_cast<size_t>(msqid) >= kMaxSysvQueues
            || !m_queues[static_cast<size_t>(msqid)].active)
            return victorios::abi::kErrInvalidArg;

        SysvMsgQueue& q = m_queues[static_cast<size_t>(msqid)];
        if (creds != nullptr && !checkFileAccess(*creds, q.mode, q.uid, q.gid, kAccessRead))
            return victorios::abi::kErrPermission;
        size_t matchIdx = kMaxSysvQueueDepth;
        for (size_t i = 0U; i < q.qnum; ++i) {
            const int64_t t = q.slots[i].mtype;
            if (msgtyp == 0LL || (msgtyp > 0LL && t == msgtyp)
                || (msgtyp < 0LL && t <= -msgtyp)) {
                matchIdx = i;
                break;
            }
        }
        if (matchIdx == kMaxSysvQueueDepth)
            return victorios::abi::kErrNoMsg;

        const SysvMsgSlot& slot = q.slots[matchIdx];
        if (slot.length > maxBytes && !allowTruncate)
            return victorios::abi::kErrMsgSize;

        outType = slot.mtype;
        const size_t fullLength = slot.length;
        const size_t copied = fullLength > maxBytes ? maxBytes : fullLength;
        for (size_t i = 0U; i < copied; ++i)
            outPayload[i] = slot.data[i];

        q.cbytes -= static_cast<uint64_t>(fullLength);
        for (size_t j = matchIdx; j + 1U < q.qnum; ++j)
            q.slots[j] = q.slots[j + 1U];
        q.slots[--q.qnum] = SysvMsgSlot { };
        q.lrpid = callerPid;
        q.rtime = nowSec;
        return static_cast<int64_t>(copied);
    }

    /// @brief Inspect, update, or remove a message queue.
    /// @param msqid Queue identifier.
    /// @param cmd Control command (`kIpcStat`, `kIpcSet`, `kIpcRmid`).
    /// @param ioQueue Input/output SysvMsgQueue metadata snapshot.
    /// @param nowSec Current monotonic epoch second.
    /// @param creds Optional caller credentials for `DAC` and ownership checks.
    /// @return Zero on success, or negative errno.
    int64_t msgctl(int32_t msqid, int32_t cmd, SysvMsgQueue& ioQueue, int64_t nowSec,
        const ProcessCredentials* creds = nullptr) noexcept
    {
        if (msqid < 0 || static_cast<size_t>(msqid) >= kMaxSysvQueues
            || !m_queues[static_cast<size_t>(msqid)].active)
            return victorios::abi::kErrInvalidArg;
        SysvMsgQueue& q = m_queues[static_cast<size_t>(msqid)];
        if (cmd == kIpcRmid) {
            if (creds != nullptr && !creds->isRoot() && creds->euid != q.uid)
                return victorios::abi::kErrPerm;
            q = SysvMsgQueue { };
            return 0LL;
        }
        if (cmd == kIpcStat) {
            if (creds != nullptr && !checkFileAccess(*creds, q.mode, q.uid, q.gid, kAccessRead))
                return victorios::abi::kErrPermission;
            ioQueue = q;
            return 0LL;
        }
        if (cmd == kIpcSet) {
            if (creds != nullptr && !creds->isRoot() && creds->euid != q.uid)
                return victorios::abi::kErrPerm;
            q.mode = ioQueue.mode & 0777U;
            if (ioQueue.qbytes > 0ULL)
                q.qbytes = ioQueue.qbytes;
            q.ctime = nowSec;
            return 0LL;
        }
        return victorios::abi::kErrInvalidArg;
    }

    /// @brief Create or look up a System V semaphore set identifier.
    /// @param key System V key (`0` for `IPC_PRIVATE`).
    /// @param nsems Number of semaphores in the set.
    /// @param flags Permission bits combined with `kIpcCreat` / `kIpcExcl`.
    /// @param nowSec Current monotonic epoch second.
    /// @param creds Optional caller credentials for ownership and `DAC` checks.
    /// @return Semaphore set identifier, or negative errno.
    int64_t semget(int32_t key, int32_t nsems, int32_t flags, int64_t nowSec,
        const ProcessCredentials* creds = nullptr) noexcept
    {
        if (nsems < 0 || static_cast<size_t>(nsems) > kMaxSysvSemCount)
            return victorios::abi::kErrInvalidArg;
        if (key != 0) {
            for (size_t i = 0U; i < kMaxSysvSemSets; ++i) {
                if (m_sems[i].active && m_sems[i].key == key) {
                    if ((flags & (kIpcCreat | kIpcExcl)) == (kIpcCreat | kIpcExcl))
                        return victorios::abi::kErrExist;
                    if (nsems > static_cast<int32_t>(m_sems[i].nsems))
                        return victorios::abi::kErrInvalidArg;
                    if (creds != nullptr) {
                        const uint32_t need = ipcAccessMaskFromFlags(flags);
                        if (need != 0U
                            && !checkFileAccess(*creds, m_sems[i].mode, m_sems[i].uid,
                                m_sems[i].gid, need))
                            return victorios::abi::kErrPermission;
                    }
                    return static_cast<int64_t>(i);
                }
            }
            if ((flags & kIpcCreat) == 0)
                return victorios::abi::kErrNoEnt;
        }
        if (nsems == 0)
            return victorios::abi::kErrInvalidArg;
        for (size_t i = 0U; i < kMaxSysvSemSets; ++i) {
            if (!m_sems[i].active) {
                m_sems[i] = SysvSemSet { };
                m_sems[i].active = true;
                m_sems[i].key = key;
                m_sems[i].mode = static_cast<uint32_t>(flags) & 0777U;
                m_sems[i].uid = creds != nullptr ? creds->euid : 0U;
                m_sems[i].gid = creds != nullptr ? creds->egid : 0U;
                m_sems[i].nsems = static_cast<uint16_t>(nsems);
                m_sems[i].ctime = nowSec;
                return static_cast<int64_t>(i);
            }
        }
        return victorios::abi::kErrNoSpc;
    }

    /// @brief Apply one semaphore delta operation (`semop`).
    /// @param semid Semaphore set identifier.
    /// @param semNum Zero-based semaphore index inside the set.
    /// @param op Signed operation delta.
    /// @param flags Optional `kIpcNowait` bits.
    /// @param callerPid Calling process identifier.
    /// @param nowSec Current monotonic epoch second.
    /// @param creds Optional caller credentials for `DAC` checks.
    /// @return Zero on success, or negative errno (`kErrAgain` when blocked).
    int64_t semop(int32_t semid, uint16_t semNum, int16_t op, int16_t flags,
        int32_t callerPid, int64_t nowSec,
        const ProcessCredentials* creds = nullptr) noexcept
    {
        if (semid < 0 || static_cast<size_t>(semid) >= kMaxSysvSemSets
            || !m_sems[static_cast<size_t>(semid)].active)
            return victorios::abi::kErrInvalidArg;
        SysvSemSet& s = m_sems[static_cast<size_t>(semid)];
        if (semNum >= s.nsems)
            return victorios::abi::kErrInvalidArg;
        if (creds != nullptr) {
            const uint32_t need = op == 0 ? kAccessRead : kAccessWrite;
            if (!checkFileAccess(*creds, s.mode, s.uid, s.gid, need))
                return victorios::abi::kErrPermission;
        }
        (void)flags;
        const int32_t cur = s.values[semNum];
        if (op == 0) {
            if (cur != 0) {
                ++s.zcnt[semNum];
                return victorios::abi::kErrAgain;
            }
        } else if (op < 0) {
            if (cur + static_cast<int32_t>(op) < 0) {
                ++s.ncnt[semNum];
                return victorios::abi::kErrAgain;
            }
            s.values[semNum] = cur + static_cast<int32_t>(op);
            if (s.ncnt[semNum] > 0)
                --s.ncnt[semNum];
        } else {
            s.values[semNum] = cur + static_cast<int32_t>(op);
        }
        s.lastPid[semNum] = callerPid;
        s.otime = nowSec;
        return 0LL;
    }

    /// @brief Control or inspect a System V semaphore set (`semctl`).
    /// @param semid Semaphore set identifier.
    /// @param semNum Zero-based semaphore index.
    /// @param cmd Control command (`kIpcRmid`, `kIpcStat`, `kIpcSet`, `kSemGetVal`, `kSemSetVal`, `kSemGetPid`).
    /// @param inOutVal Input or output scalar value / mode bits.
    /// @param ioSet Output metadata snapshot on `kIpcStat`.
    /// @param callerPid Calling process identifier.
    /// @param nowSec Current monotonic epoch second.
    /// @param creds Optional caller credentials for `DAC` and ownership checks.
    /// @return Command result (`>= 0`) on success, or negative errno.
    int64_t semctl(int32_t semid, int32_t semNum, int32_t cmd, int32_t inOutVal,
        SysvSemSet& ioSet, int32_t callerPid, int64_t nowSec,
        const ProcessCredentials* creds = nullptr) noexcept
    {
        if (semid < 0 || static_cast<size_t>(semid) >= kMaxSysvSemSets
            || !m_sems[static_cast<size_t>(semid)].active)
            return victorios::abi::kErrInvalidArg;
        SysvSemSet& s = m_sems[static_cast<size_t>(semid)];
        if (cmd == kIpcRmid) {
            if (creds != nullptr && !creds->isRoot() && creds->euid != s.uid)
                return victorios::abi::kErrPerm;
            s = SysvSemSet { };
            return 0LL;
        }
        if (cmd == kIpcStat) {
            if (creds != nullptr && !checkFileAccess(*creds, s.mode, s.uid, s.gid, kAccessRead))
                return victorios::abi::kErrPermission;
            ioSet = s;
            return 0LL;
        }
        if (cmd == kIpcSet) {
            if (creds != nullptr && !creds->isRoot() && creds->euid != s.uid)
                return victorios::abi::kErrPerm;
            s.mode = static_cast<uint32_t>(inOutVal) & 0777U;
            s.ctime = nowSec;
            return 0LL;
        }
        if (semNum < 0 || semNum >= static_cast<int32_t>(s.nsems))
            return victorios::abi::kErrInvalidArg;
        if (cmd == kSemGetVal) {
            if (creds != nullptr && !checkFileAccess(*creds, s.mode, s.uid, s.gid, kAccessRead))
                return victorios::abi::kErrPermission;
            return static_cast<int64_t>(s.values[semNum]);
        }
        if (cmd == kSemSetVal) {
            if (creds != nullptr && !checkFileAccess(*creds, s.mode, s.uid, s.gid, kAccessWrite))
                return victorios::abi::kErrPermission;
            if (inOutVal < 0)
                return victorios::abi::kErrRange;
            s.values[semNum] = inOutVal;
            s.lastPid[semNum] = callerPid;
            s.ctime = nowSec;
            return 0LL;
        }
        if (cmd == kSemGetPid || cmd == kSemGetNcnt || cmd == kSemGetZcnt) {
            if (creds != nullptr && !checkFileAccess(*creds, s.mode, s.uid, s.gid, kAccessRead))
                return victorios::abi::kErrPermission;
            if (cmd == kSemGetPid)
                return static_cast<int64_t>(s.lastPid[semNum]);
            if (cmd == kSemGetNcnt)
                return static_cast<int64_t>(s.ncnt[semNum]);
            return static_cast<int64_t>(s.zcnt[semNum]);
        }
        return victorios::abi::kErrInvalidArg;
    }

    /// @brief Create or look up a System V shared memory identifier.
    /// @param key System V key (`0` for `IPC_PRIVATE`).
    /// @param sizeBytes Requested segment byte length.
    /// @param flags Permission bits combined with `kIpcCreat` / `kIpcExcl`.
    /// @param callerPid Creator process identifier.
    /// @param nowSec Current monotonic epoch second.
    /// @param creds Optional caller credentials for ownership and `DAC` checks.
    /// @return Shared memory identifier, or negative errno.
    int64_t shmget(int32_t key, uint64_t sizeBytes, int32_t flags, int32_t callerPid,
        int64_t nowSec, const ProcessCredentials* creds = nullptr) noexcept
    {
        if (key != 0) {
            for (size_t i = 0U; i < kMaxSysvShmSegs; ++i) {
                if (m_shms[i].active && m_shms[i].key == key) {
                    if ((flags & (kIpcCreat | kIpcExcl)) == (kIpcCreat | kIpcExcl))
                        return victorios::abi::kErrExist;
                    if (sizeBytes > m_shms[i].sizeBytes)
                        return victorios::abi::kErrInvalidArg;
                    if (creds != nullptr) {
                        const uint32_t need = ipcAccessMaskFromFlags(flags);
                        if (need != 0U
                            && !checkFileAccess(*creds, m_shms[i].mode, m_shms[i].uid,
                                m_shms[i].gid, need))
                            return victorios::abi::kErrPermission;
                    }
                    return static_cast<int64_t>(i);
                }
            }
            if ((flags & kIpcCreat) == 0)
                return victorios::abi::kErrNoEnt;
        }
        if (sizeBytes == 0ULL)
            return victorios::abi::kErrInvalidArg;
        for (size_t i = 0U; i < kMaxSysvShmSegs; ++i) {
            if (!m_shms[i].active) {
                m_shms[i] = SysvShmSeg { };
                m_shms[i].active = true;
                m_shms[i].key = key;
                m_shms[i].mode = static_cast<uint32_t>(flags) & 0777U;
                m_shms[i].uid = creds != nullptr ? creds->euid : 0U;
                m_shms[i].gid = creds != nullptr ? creds->egid : 0U;
                m_shms[i].sizeBytes = sizeBytes;
                m_shms[i].cpid = callerPid;
                m_shms[i].ctime = nowSec;
                return static_cast<int64_t>(i);
            }
        }
        return victorios::abi::kErrNoSpc;
    }

    /// @brief Check whether `creds` has permission to remove shared memory segment `shmid`.
    /// @param shmid Shared memory identifier.
    /// @param creds Optional caller credentials (null skips the check).
    /// @return True when segment is active and caller owns it or is root.
    bool canRemoveShm(int32_t shmid, const ProcessCredentials* creds) const noexcept
    {
        if (shmid < 0 || static_cast<size_t>(shmid) >= kMaxSysvShmSegs)
            return false;
        const SysvShmSeg& seg = m_shms[static_cast<size_t>(shmid)];
        if (!seg.active)
            return false;
        return creds == nullptr || creds->isRoot() || creds->euid == seg.uid;
    }

    /// @brief Access a shared memory segment by identifier for backing setup.
    /// @param shmid Shared memory identifier.
    /// @return Pointer to the segment, or `nullptr` when invalid or inactive.
    SysvShmSeg* shmAt(int32_t shmid) noexcept
    {
        if (shmid < 0 || static_cast<size_t>(shmid) >= kMaxSysvShmSegs
            || !m_shms[static_cast<size_t>(shmid)].active)
            return nullptr;
        return &m_shms[static_cast<size_t>(shmid)];
    }

    /// @brief Control, attach, or detach a System V shared memory segment (`shmctl`).
    /// @param shmid Shared memory identifier.
    /// @param cmd Control command (`kIpcStat`, `kIpcSet`, `kIpcRmid`, `kShmAttach`, `kShmDetach`).
    /// @param modeArg Permission bits for `kIpcSet`, or `SHM_RDONLY` (`010000`) for `kShmAttach`.
    /// @param ioSeg Output metadata snapshot on `kIpcStat` and `kShmAttach`.
    /// @param callerPid Calling process identifier.
    /// @param nowSec Current monotonic epoch second.
    /// @param creds Optional caller credentials for `DAC` and ownership checks.
    /// @return Zero on success, or negative errno.
    int64_t shmctl(int32_t shmid, int32_t cmd, uint32_t modeArg, SysvShmSeg& ioSeg,
        int32_t callerPid, int64_t nowSec,
        const ProcessCredentials* creds = nullptr) noexcept
    {
        if (shmid < 0 || static_cast<size_t>(shmid) >= kMaxSysvShmSegs
            || !m_shms[static_cast<size_t>(shmid)].active)
            return victorios::abi::kErrInvalidArg;
        SysvShmSeg& seg = m_shms[static_cast<size_t>(shmid)];
        if (cmd == kIpcRmid) {
            if (creds != nullptr && !creds->isRoot() && creds->euid != seg.uid)
                return victorios::abi::kErrPerm;
            seg = SysvShmSeg { };
            return 0LL;
        }
        if (cmd == kIpcStat) {
            if (creds != nullptr && !checkFileAccess(*creds, seg.mode, seg.uid, seg.gid, kAccessRead))
                return victorios::abi::kErrPermission;
            ioSeg = seg;
            return 0LL;
        }
        if (cmd == kIpcSet) {
            if (creds != nullptr && !creds->isRoot() && creds->euid != seg.uid)
                return victorios::abi::kErrPerm;
            seg.mode = modeArg & 0777U;
            seg.ctime = nowSec;
            return 0LL;
        }
        if (cmd == kShmAttach) {
            if (creds != nullptr) {
                const bool rdOnly = (modeArg & 010000U) != 0U;
                const uint32_t need = rdOnly ? kAccessRead : (kAccessRead | kAccessWrite);
                if (!checkFileAccess(*creds, seg.mode, seg.uid, seg.gid, need))
                    return victorios::abi::kErrPermission;
            }
            ++seg.nattch;
            seg.lpid = callerPid;
            seg.atime = nowSec;
            ioSeg = seg;
            return 0LL;
        }
        if (cmd == kShmDetach) {
            if (seg.nattch > 0ULL)
                --seg.nattch;
            seg.lpid = callerPid;
            seg.dtime = nowSec;
            return 0LL;
        }
        return victorios::abi::kErrInvalidArg;
    }

private:
    /// @brief Derive requested `DAC` access bits from System V permission flag bits.
    /// @param flags Raw flag integer passed to `msgget`, `semget`, or `shmget`.
    /// @return Combined `kAccessRead` / `kAccessWrite` mask.
    static constexpr uint32_t ipcAccessMaskFromFlags(int32_t flags) noexcept
    {
        uint32_t mask = 0U;
        if ((flags & 0444) != 0)
            mask |= kAccessRead;
        if ((flags & 0222) != 0)
            mask |= kAccessWrite;
        return mask;
    }
    /// @brief Fixed array of System V message queues.
    SysvMsgQueue m_queues[kMaxSysvQueues] { };
    /// @brief Fixed array of System V semaphore sets.
    SysvSemSet m_sems[kMaxSysvSemSets] { };
    /// @brief Fixed array of System V shared memory metadata entries.
    SysvShmSeg m_shms[kMaxSysvShmSegs] { };
};

} // namespace victorios::sys
