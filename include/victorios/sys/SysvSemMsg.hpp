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

/// @brief Maximum positive System V semaphore value (`SEMVMX`).
inline constexpr int32_t kSemVmx = 32767;

/// @brief System V creation flag allocating a key when missing (`IPC_CREAT`).
inline constexpr int32_t kIpcCreat = 0x200;

/// @brief System V creation flag failing when `key` exists (`IPC_EXCL`).
inline constexpr int32_t kIpcExcl = 0x400;

/// @brief System V non-blocking operation flag (`IPC_NOWAIT`).
inline constexpr int32_t kIpcNowait = 0x800;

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
/// @satisfies VICTORIOS-SRV-POSIX-001-20
struct SysvMsgSlot {
    /// @brief Positive message type field (`mtype`), or zero when empty.
    int64_t mtype { 0LL };
    /// @brief Byte length of the payload stored in `data`.
    size_t length { 0U };
    /// @brief Raw message byte payload.
    uint8_t data[kMaxSysvMsgBytes] {};
};

/// @brief Fixed-capacity System V message queue state.
/// @satisfies VICTORIOS-SRV-POSIX-001-20
struct SysvMsgQueue {
    /// @brief Active allocation flag.
    bool active { false };
    /// @brief System V Inter-Process Communication (IPC) key associated with this queue.
    int32_t key { 0 };
    /// @brief Unix permission mode bits (`0777`).
    uint32_t mode { 0x1A4U };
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
    SysvMsgSlot slots[kMaxSysvQueueDepth] {};
};

/// @brief Fixed-capacity System V semaphore set state.
/// @satisfies VICTORIOS-SRV-POSIX-001-20
struct SysvSemSet {
    /// @brief Active allocation flag.
    bool active { false };
    /// @brief System V IPC key.
    int32_t key { 0 };
    /// @brief Unix permission mode bits (`0777`).
    uint32_t mode { 0x1A4U };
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
    int32_t values[kMaxSysvSemCount] {};
    /// @brief Last modifier process identifier per semaphore.
    int32_t lastPid[kMaxSysvSemCount] {};
    /// @brief Wait-for-greater-than-zero waiter count per semaphore (`GETNCNT`).
    uint16_t ncnt[kMaxSysvSemCount] {};
    /// @brief Wait-for-zero waiter count per semaphore (`GETZCNT`).
    uint16_t zcnt[kMaxSysvSemCount] {};
};

/// @brief System V shared memory segment metadata record.
/// @satisfies VICTORIOS-SRV-POSIX-001-20
struct SysvShmSeg {
    /// @brief Active allocation flag.
    bool active { false };
    /// @brief System V IPC key.
    int32_t key { 0 };
    /// @brief Unix permission mode bits (`0777`).
    uint32_t mode { 0x1A4U };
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
    /// @brief True once `IPC_RMID` marked this segment for deferred destruction when `nattch` reaches zero.
    bool markedRemove { false };
    /// @brief Virtual address of the backing mapping inside the posix server.
    uint64_t virtBacking { 0ULL };
};

/// @brief Caller process context for System V IPC operations.
/// @satisfies VICTORIOS-SRV-POSIX-001-20
struct SysvCallerContext {
    /// @brief Calling process identifier.
    int32_t callerPid { 0 };
    /// @brief Current monotonic epoch second.
    int64_t nowSec { 0LL };
    /// @brief Optional caller credentials for `DAC` and ownership checks.
    const ProcessCredentials* creds { nullptr };
};

/// @brief Parameters for receiving a System V message.
/// @satisfies VICTORIOS-SRV-POSIX-001-20
struct SysvMsgRecvArgs {
    /// @brief Queue identifier returned by `msgget()`.
    int32_t msqid { -1 };
    /// @brief Message type selector (`0` any, `> 0` exact, `< 0` <= `|msgtyp|`).
    int64_t msgtyp { 0LL };
    /// @brief Destination byte buffer.
    uint8_t* outPayload { nullptr };
    /// @brief Capacity of `outPayload` in bytes.
    size_t maxBytes { 0U };
    /// @brief True (`MSG_NOERROR`) to truncate oversized payloads to `maxBytes`.
    bool allowTruncate { false };
};

/// @brief Command selector and scalar argument for `semctl()`.
/// @satisfies VICTORIOS-SRV-POSIX-001-20
struct SysvSemCtlArgs {
    /// @brief Semaphore set identifier.
    int32_t semid { -1 };
    /// @brief Zero-based semaphore index inside the set.
    int32_t semNum { 0 };
    /// @brief Control command (`kIpcRmid`, `kIpcStat`, `kIpcSet`, `kSemGetVal`, `kSemSetVal`, `kSemGetPid`).
    int32_t cmd { 0 };
    /// @brief Input or output scalar value or permission mode bits.
    int32_t inOutVal { 0 };
};

/// @brief Stateless helpers for System V message queues and semaphore sets.
/// @satisfies VICTORIOS-SRV-POSIX-001-20
struct SysvSemMsgOps {
    /// @brief Check whether `creds` owns `obj` or holds root privilege.
    /// @tparam Obj System V object type carrying `uid`.
    /// @param obj Target IPC object.
    /// @param creds Optional caller credentials.
    /// @return True when permitted.
    template <typename Obj> static bool isObjectOwner(const Obj& obj, const ProcessCredentials* creds) noexcept
    {
        return (creds == nullptr) || creds->isRoot() || (creds->euid == obj.uid);
    }

    /// @brief Check discretionary access permissions for `creds` on `obj`.
    /// @tparam Obj System V object type carrying `mode`, `uid`, and `gid`.
    /// @param obj Target IPC object.
    /// @param creds Optional caller credentials.
    /// @param access Required `kAccessRead` / `kAccessWrite` mask.
    /// @return True when permitted.
    template <typename Obj>
    static bool hasObjectAccess(const Obj& obj, const ProcessCredentials* creds, uint32_t access) noexcept
    {
        return (creds == nullptr) || (access == 0U) || checkFileAccess(*creds, obj.mode, obj.uid, obj.gid, access);
    }

    /// @brief Locate the first queued message matching `msgtyp`.
    /// @param q Queue to inspect.
    /// @param msgtyp Selector (`0` any, `> 0` exact, `< 0` <= `|msgtyp|`).
    /// @return Slot index, or `kMaxSysvQueueDepth` when none matches.
    static size_t findMatchingMsg(const SysvMsgQueue& q, int64_t msgtyp) noexcept
    {
        for (size_t i = 0U; i < q.qnum; ++i) {
            const int64_t t = q.slots[i].mtype;
            if ((msgtyp == 0LL) || ((msgtyp > 0LL) && (t == msgtyp)) || ((msgtyp < 0LL) && (t <= -msgtyp)))
                return i;
        }
        return kMaxSysvQueueDepth;
    }

    /// @brief Remove one slot from `q`, compact remaining slots, and update receive timestamps.
    /// @param q Queue to mutate.
    /// @param matchIdx Index of the slot to remove.
    /// @param fullLength Original byte length of the removed message.
    /// @param ctx Calling process context.
    static void popMsgSlot(SysvMsgQueue& q, size_t matchIdx, size_t fullLength, const SysvCallerContext& ctx) noexcept
    {
        q.cbytes -= static_cast<uint64_t>(fullLength);
        for (size_t j = matchIdx; j + 1U < q.qnum; ++j)
            q.slots[j] = q.slots[j + 1U];
        q.slots[--q.qnum] = SysvMsgSlot {};
        q.lrpid           = ctx.callerPid;
        q.rtime           = ctx.nowSec;
    }

    /// @brief Apply one signed delta to semaphore `semNum` in `s`.
    /// @param s Active semaphore set.
    /// @param semNum Zero-based semaphore index.
    /// @param op Signed operation delta.
    /// @return Zero on success, or `kErrAgain` when the operation would block.
    static int64_t applySemDelta(SysvSemSet& s, uint16_t semNum, int16_t op) noexcept
    {
        const int32_t cur = s.values[semNum];
        if (op == 0) {
            if (cur != 0)
                return victorios::abi::kErrAgain;
            return 0LL;
        }
        if (op < 0) {
            if ((cur + static_cast<int32_t>(op)) < 0)
                return victorios::abi::kErrAgain;
            s.values[semNum] = cur + static_cast<int32_t>(op);
            return 0LL;
        }
        if (static_cast<int32_t>(op) > (kSemVmx - cur))
            return victorios::abi::kErrRange;
        s.values[semNum] = cur + static_cast<int32_t>(op);
        return 0LL;
    }

    /// @brief Execute a per-semaphore `semctl` command (`GETVAL`, `SETVAL`, `GETPID`, `GETNCNT`, `GETZCNT`).
    /// @param s Active semaphore set.
    /// @param args Command selector, index, and value.
    /// @param ctx Calling process context.
    /// @return Command result (`>= 0`), or negative errno.
    static int64_t semctlElement(SysvSemSet& s, const SysvSemCtlArgs& args, const SysvCallerContext& ctx) noexcept
    {
        if (args.cmd == kSemSetVal) {
            if (!hasObjectAccess(s, ctx.creds, kAccessWrite))
                return victorios::abi::kErrPermission;
            if ((args.inOutVal < 0) || (args.inOutVal > kSemVmx))
                return victorios::abi::kErrRange;
            s.values[args.semNum]  = args.inOutVal;
            s.lastPid[args.semNum] = ctx.callerPid;
            s.ctime                = ctx.nowSec;
            return 0LL;
        }
        if (!hasObjectAccess(s, ctx.creds, kAccessRead))
            return victorios::abi::kErrPermission;
        if (args.cmd == kSemGetVal)
            return static_cast<int64_t>(s.values[args.semNum]);
        if (args.cmd == kSemGetPid)
            return static_cast<int64_t>(s.lastPid[args.semNum]);
        if (args.cmd == kSemGetNcnt)
            return static_cast<int64_t>(s.ncnt[args.semNum]);
        if (args.cmd == kSemGetZcnt)
            return static_cast<int64_t>(s.zcnt[args.semNum]);
        return victorios::abi::kErrInvalidArg;
    }

    /// @brief Derive requested `DAC` access bits from System V permission flag bits.
    /// @param flags Raw flag integer passed to `msgget`, `semget`, or `shmget`.
    /// @return Combined `kAccessRead` / `kAccessWrite` mask.
    static constexpr uint32_t ipcAccessMaskFromFlags(int32_t flags) noexcept
    {
        uint32_t mask = 0U;
        if ((static_cast<unsigned int>(flags) & 0x124U) != 0)
            mask |= kAccessRead;
        if ((static_cast<unsigned int>(flags) & 0x92U) != 0)
            mask |= kAccessWrite;
        return mask;
    }
};

} // namespace victorios::sys
