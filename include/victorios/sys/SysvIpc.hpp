#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/sys/Credentials.hpp"
#include "victorios/sys/SysvSemMsg.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief System V IPC registry for message queues, semaphores, and shared memory.
namespace victorios::sys {

/// @brief Freestanding System V IPC registry managing message queues, semaphores, and shared memory metadata.
/// @satisfies VICTORIOS-SRV-POSIX-001-08
class SysvIpcTable {
public:
    /// @brief Construct an empty SysvIpcTable.
    constexpr SysvIpcTable() noexcept = default;

    /// @brief Reset all message queues, semaphore sets, and shared memory segments.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    constexpr void reset() noexcept
    {
        for (size_t i = 0U; i < kMaxSysvQueues; ++i)
            m_queues[i] = SysvMsgQueue {};
        for (size_t i = 0U; i < kMaxSysvSemSets; ++i)
            m_sems[i] = SysvSemSet {};
        for (size_t i = 0U; i < kMaxSysvShmSegs; ++i)
            m_shms[i] = SysvShmSeg {};
    }

    /// @brief Alias for caller process context.
    using CallerContext = SysvCallerContext;
    /// @brief Alias for message-receive parameters.
    using MsgRecvArgs = SysvMsgRecvArgs;
    /// @brief Alias for semaphore control parameters.
    using SemCtlArgs = SysvSemCtlArgs;

    /// @brief Create or look up a System V message queue identifier.
    /// @param key System V key (`0` for `IPC_PRIVATE`).
    /// @param flags Permission bits combined with `kIpcCreat` / `kIpcExcl`.
    /// @param nowSec Current monotonic epoch second.
    /// @param creds Optional caller credentials for ownership and `DAC` checks.
    /// @return Queue identifier `[0..kMaxSysvQueues - 1]`, or negative errno.
    int64_t msgget(int32_t key, int32_t flags, int64_t nowSec, const ProcessCredentials* creds = nullptr) noexcept
    {
        if (key != 0) {
            const int64_t found = lookupExistingQueue(key, flags, creds);
            if (found != kErrMissKey)
                return found;
            if ((static_cast<unsigned int>(flags) & static_cast<unsigned int>(kIpcCreat)) == 0)
                return victorios::abi::kErrNoEnt;
        }
        return allocateQueue(key, flags, nowSec, creds);
    }

    /// @brief Enqueue a message onto queue `msqid`.
    /// @param msqid Queue identifier returned by msgget().
    /// @param mtype Positive message type.
    /// @param payload Source payload bytes.
    /// @param length Byte length of payload.
    /// @param ctx Calling process identifier, timestamp, and credentials.
    /// @return Zero on success, or negative errno.
    int64_t msgsnd(
        int32_t msqid, int64_t mtype, const uint8_t* payload, size_t length, const CallerContext& ctx) noexcept
    {
        SysvMsgQueue* q = activeQueue(msqid);
        if ((q == nullptr) || (mtype <= 0LL) || (length > kMaxSysvMsgBytes) || ((length > 0U) && (payload == nullptr)))
            return victorios::abi::kErrInvalidArg;
        if (!hasObjectAccess(*q, ctx.creds, kAccessWrite))
            return victorios::abi::kErrPermission;
        if (q->qnum >= kMaxSysvQueueDepth)
            return victorios::abi::kErrAgain;
        if ((static_cast<uint64_t>(length) > q->qbytes) || (q->cbytes > (q->qbytes - static_cast<uint64_t>(length))))
            return victorios::abi::kErrAgain;

        SysvMsgSlot& slot = q->slots[q->qnum++];
        slot.mtype        = mtype;
        slot.length       = length;
        for (size_t i = 0U; i < length; ++i)
            slot.data[i] = payload[i];
        q->cbytes += static_cast<uint64_t>(length);
        q->lspid = ctx.callerPid;
        q->stime = ctx.nowSec;
        return 0LL;
    }

    /// @brief Dequeue a matching message from queue `msqid`.
    /// @param args Queue identifier, selector, output buffer, capacity, and truncation flag.
    /// @param outType Output message type.
    /// @param ctx Calling process identifier, timestamp, and credentials.
    /// @return Received payload byte count, or negative errno.
    int64_t msgrcv(const MsgRecvArgs& args, int64_t& outType, const CallerContext& ctx) noexcept
    {
        SysvMsgQueue* q = activeQueue(args.msqid);
        if (q == nullptr)
            return victorios::abi::kErrInvalidArg;
        if (!hasObjectAccess(*q, ctx.creds, kAccessRead))
            return victorios::abi::kErrPermission;
        const size_t matchIdx = SysvSemMsgOps::findMatchingMsg(*q, args.msgtyp);
        if (matchIdx == kMaxSysvQueueDepth)
            return victorios::abi::kErrNoMsg;

        const SysvMsgSlot& slot = q->slots[matchIdx];
        if ((slot.length > args.maxBytes) && !args.allowTruncate)
            return victorios::abi::kErrMsgSize;

        outType                 = slot.mtype;
        const size_t fullLength = slot.length;
        const size_t copied     = fullLength > args.maxBytes ? args.maxBytes : fullLength;
        for (size_t i = 0U; i < copied; ++i)
            args.outPayload[i] = slot.data[i];
        SysvSemMsgOps::popMsgSlot(*q, matchIdx, fullLength, ctx);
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
        SysvMsgQueue* q = activeQueue(msqid);
        if (q == nullptr)
            return victorios::abi::kErrInvalidArg;
        if (cmd == kIpcRmid) {
            if (!isObjectOwner(*q, creds))
                return victorios::abi::kErrPerm;
            *q = SysvMsgQueue {};
            return 0LL;
        }
        if (cmd == kIpcStat) {
            if (!hasObjectAccess(*q, creds, kAccessRead))
                return victorios::abi::kErrPermission;
            ioQueue = *q;
            return 0LL;
        }
        if (cmd == kIpcSet) {
            if (!isObjectOwner(*q, creds))
                return victorios::abi::kErrPerm;
            if ((ioQueue.qbytes > q->qbytes) && (creds != nullptr) && !creds->isRoot())
                return victorios::abi::kErrPerm;
            q->mode = ioQueue.mode & 0x1FFU;
            if (ioQueue.qbytes > 0ULL)
                q->qbytes = ioQueue.qbytes;
            q->ctime = nowSec;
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
    int64_t semget(
        int32_t key, int32_t nsems, int32_t flags, int64_t nowSec, const ProcessCredentials* creds = nullptr) noexcept
    {
        if ((nsems < 0) || (static_cast<size_t>(nsems) > kMaxSysvSemCount))
            return victorios::abi::kErrInvalidArg;
        if (key != 0) {
            const int64_t found = lookupExistingSemSet(key, nsems, flags, creds);
            if (found != kErrMissKey)
                return found;
            if ((static_cast<unsigned int>(flags) & static_cast<unsigned int>(kIpcCreat)) == 0)
                return victorios::abi::kErrNoEnt;
        }
        if (nsems == 0)
            return victorios::abi::kErrInvalidArg;
        return allocateSemSet(key, nsems, flags, nowSec, creds);
    }

    /// @brief Apply one semaphore delta operation (`semop`).
    /// @param semid Semaphore set identifier.
    /// @param semNum Zero-based semaphore index inside the set.
    /// @param op Signed operation delta.
    /// @param flags Optional `kIpcNowait` bits.
    /// @param ctx Calling process identifier, timestamp, and credentials.
    /// @return Zero on success, or negative errno (`kErrAgain` when blocked).
    int64_t semop(int32_t semid, uint16_t semNum, int16_t op, int16_t flags, const CallerContext& ctx) noexcept
    {
        SysvSemSet* s = activeSemSet(semid);
        if ((s == nullptr) || (semNum >= s->nsems))
            return victorios::abi::kErrInvalidArg;
        const uint32_t need = op == 0 ? kAccessRead : kAccessWrite;
        if (!hasObjectAccess(*s, ctx.creds, need))
            return victorios::abi::kErrPermission;
        (void)flags;
        const int64_t rc = SysvSemMsgOps::applySemDelta(*s, semNum, op);
        if (rc != 0LL)
            return rc;
        s->lastPid[semNum] = ctx.callerPid;
        s->otime           = ctx.nowSec;
        return 0LL;
    }

    /// @brief Control or inspect a System V semaphore set (`semctl`).
    /// @param args Semaphore set identifier, index, command, and scalar value.
    /// @param ioSet Output metadata snapshot on `kIpcStat`.
    /// @param ctx Calling process identifier, timestamp, and credentials.
    /// @return Command result (`>= 0`) on success, or negative errno.
    int64_t semctl(const SemCtlArgs& args, SysvSemSet& ioSet, const CallerContext& ctx) noexcept
    {
        SysvSemSet* s = activeSemSet(args.semid);
        if (s == nullptr)
            return victorios::abi::kErrInvalidArg;
        if (args.cmd == kIpcRmid) {
            if (!isObjectOwner(*s, ctx.creds))
                return victorios::abi::kErrPerm;
            *s = SysvSemSet {};
            return 0LL;
        }
        if (args.cmd == kIpcStat) {
            if (!hasObjectAccess(*s, ctx.creds, kAccessRead))
                return victorios::abi::kErrPermission;
            ioSet = *s;
            return 0LL;
        }
        if (args.cmd == kIpcSet) {
            if (!isObjectOwner(*s, ctx.creds))
                return victorios::abi::kErrPerm;
            s->mode  = static_cast<uint32_t>(args.inOutVal) & 0x1FFU;
            s->ctime = ctx.nowSec;
            return 0LL;
        }
        if ((args.semNum < 0) || (args.semNum >= static_cast<int32_t>(s->nsems)))
            return victorios::abi::kErrInvalidArg;
        return SysvSemMsgOps::semctlElement(*s, args, ctx);
    }

    /// @brief Create or look up a System V shared memory identifier.
    /// @param key System V key (`0` for `IPC_PRIVATE`).
    /// @param sizeBytes Requested segment byte length.
    /// @param flags Permission bits combined with `kIpcCreat` / `kIpcExcl`.
    /// @param ctx Creator process identifier, timestamp, and credentials.
    /// @return Shared memory identifier, or negative errno.
    int64_t shmget(int32_t key, uint64_t sizeBytes, int32_t flags, const CallerContext& ctx) noexcept
    {
        if (key != 0) {
            const int64_t found = lookupExistingShm(key, sizeBytes, flags, ctx.creds);
            if (found != kErrMissKey)
                return found;
            if ((static_cast<unsigned int>(flags) & static_cast<unsigned int>(kIpcCreat)) == 0)
                return victorios::abi::kErrNoEnt;
        }
        if (sizeBytes == 0ULL)
            return victorios::abi::kErrInvalidArg;
        return allocateShm(key, sizeBytes, flags, ctx);
    }

    /// @brief Check whether `creds` has permission to remove shared memory segment `shmid`.
    /// @param shmid Shared memory identifier.
    /// @param creds Optional caller credentials (null skips the check).
    /// @return True when segment is active and caller owns it or is root.
    bool canRemoveShm(int32_t shmid, const ProcessCredentials* creds) const noexcept
    {
        if ((shmid < 0) || (static_cast<size_t>(shmid) >= kMaxSysvShmSegs))
            return false;
        const SysvShmSeg& seg = m_shms[static_cast<size_t>(shmid)];
        if (!seg.active)
            return false;
        return isObjectOwner(seg, creds);
    }

    /// @brief Access a shared memory segment by identifier for backing setup.
    /// @param shmid Shared memory identifier.
    /// @return Pointer to the segment, or `nullptr` when invalid or inactive.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - returns mutable pointer to internal storage
    SysvShmSeg* shmAt(int32_t shmid) noexcept
    {
        if ((shmid < 0) || (static_cast<size_t>(shmid) >= kMaxSysvShmSegs)
            || !m_shms[static_cast<size_t>(shmid)].active)
            return nullptr;
        return &m_shms[static_cast<size_t>(shmid)];
    }

    /// @brief Control, attach, or detach a System V shared memory segment (`shmctl`).
    /// @param shmid Shared memory identifier.
    /// @param cmd Control command (`kIpcStat`, `kIpcSet`, `kIpcRmid`, `kShmAttach`, `kShmDetach`).
    /// @param modeArg Permission bits for `kIpcSet`, or `SHM_RDONLY` (`010000`) for `kShmAttach`.
    /// @param ioSeg Output metadata snapshot on `kIpcStat` and `kShmAttach`.
    /// @param ctx Calling process identifier, timestamp, and credentials.
    /// @return Zero on success, or negative errno.
    int64_t shmctl(int32_t shmid, int32_t cmd, uint32_t modeArg, SysvShmSeg& ioSeg, const CallerContext& ctx) noexcept
    {
        SysvShmSeg* seg = shmAt(shmid);
        if (seg == nullptr)
            return victorios::abi::kErrInvalidArg;
        if (cmd == kIpcRmid)
            return shmctlRmid(*seg, ctx.creds);
        if (cmd == kIpcStat) {
            if (!hasObjectAccess(*seg, ctx.creds, kAccessRead))
                return victorios::abi::kErrPermission;
            ioSeg = *seg;
            return 0LL;
        }
        if (cmd == kIpcSet) {
            if (!isObjectOwner(*seg, ctx.creds))
                return victorios::abi::kErrPerm;
            seg->mode  = modeArg & 0x1FFU;
            seg->ctime = ctx.nowSec;
            return 0LL;
        }
        if (cmd == kShmAttach)
            return shmctlAttach(*seg, modeArg, ioSeg, ctx);
        if (cmd == kShmDetach)
            return shmctlDetach(*seg, ctx);
        return victorios::abi::kErrInvalidArg;
    }

private:
    /// @brief Remove a shared memory segment immediately or mark it for deferred release when attached.
    /// @param seg Target shared memory segment.
    /// @param creds Optional caller credentials.
    /// @return Zero on success, or `kErrPerm`.
    static int64_t shmctlRmid(SysvShmSeg& seg, const ProcessCredentials* creds) noexcept
    {
        if (!isObjectOwner(seg, creds))
            return victorios::abi::kErrPerm;
        if (seg.nattch > 0ULL) {
            seg.markedRemove = true;
            seg.key          = 0;
            return 0LL;
        }
        seg = SysvShmSeg {};
        return 0LL;
    }

    /// @brief Record one shared memory detach and reclaim the slot when deferred removal completes.
    /// @param seg Target shared memory segment.
    /// @param ctx Calling process context.
    /// @return Zero on success, or negative errno.
    static int64_t shmctlDetach(SysvShmSeg& seg, const CallerContext& ctx) noexcept
    {
        if (!hasObjectAccess(seg, ctx.creds, kAccessRead) && !isObjectOwner(seg, ctx.creds))
            return victorios::abi::kErrPermission;
        if (seg.nattch == 0ULL)
            return victorios::abi::kErrInvalidArg;
        --seg.nattch;
        seg.lpid  = ctx.callerPid;
        seg.dtime = ctx.nowSec;
        if (seg.markedRemove && (seg.nattch == 0ULL))
            seg = SysvShmSeg {};
        return 0LL;
    }

    /// @brief Internal sentinel returned when a non-zero IPC key is not yet present.
    static constexpr int64_t kErrMissKey = -999999LL;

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

    /// @brief Return mutable pointer to an active message queue, or nullptr.
    /// @param msqid Queue identifier.
    /// @return Active queue pointer or nullptr.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - returns mutable pointer to internal storage
    SysvMsgQueue* activeQueue(int32_t msqid) noexcept
    {
        if ((msqid < 0) || (static_cast<size_t>(msqid) >= kMaxSysvQueues)
            || !m_queues[static_cast<size_t>(msqid)].active)
            return nullptr;
        return &m_queues[static_cast<size_t>(msqid)];
    }

    /// @brief Return mutable pointer to an active semaphore set, or nullptr.
    /// @param semid Semaphore set identifier.
    /// @return Active semaphore set pointer or nullptr.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - returns mutable pointer to internal storage
    SysvSemSet* activeSemSet(int32_t semid) noexcept
    {
        if ((semid < 0) || (static_cast<size_t>(semid) >= kMaxSysvSemSets)
            || !m_sems[static_cast<size_t>(semid)].active)
            return nullptr;
        return &m_sems[static_cast<size_t>(semid)];
    }

    /// @brief Search active message queues for `key` and validate creation and `DAC` rules.
    /// @param key Non-zero System V key.
    /// @param flags Open/creation flags.
    /// @param creds Optional caller credentials.
    /// @return Matching queue index, negative errno, or `kErrMissKey`.
    int64_t lookupExistingQueue(int32_t key, int32_t flags, const ProcessCredentials* creds) const noexcept
    {
        for (size_t i = 0U; i < kMaxSysvQueues; ++i) {
            if (!m_queues[i].active || (m_queues[i].key != key))
                continue;
            if ((static_cast<unsigned int>(flags)
                    & (static_cast<unsigned int>(kIpcCreat) | static_cast<unsigned int>(kIpcExcl)))
                == (static_cast<unsigned int>(kIpcCreat) | static_cast<unsigned int>(kIpcExcl)))
                return victorios::abi::kErrExist;
            if (!hasObjectAccess(m_queues[i], creds, SysvSemMsgOps::ipcAccessMaskFromFlags(flags)))
                return victorios::abi::kErrPermission;
            return static_cast<int64_t>(i);
        }
        return kErrMissKey;
    }

    /// @brief Allocate and initialise a fresh message queue slot.
    /// @param key System V key.
    /// @param flags Permission bits.
    /// @param nowSec Current monotonic epoch second.
    /// @param creds Optional creator credentials.
    /// @return Queue identifier, or `kErrNoSpc`.
    int64_t allocateQueue(int32_t key, int32_t flags, int64_t nowSec, const ProcessCredentials* creds) noexcept
    {
        for (size_t i = 0U; i < kMaxSysvQueues; ++i) {
            if (m_queues[i].active)
                continue;
            m_queues[i]        = SysvMsgQueue {};
            m_queues[i].active = true;
            m_queues[i].key    = key;
            m_queues[i].mode   = static_cast<uint32_t>(flags) & 0x1FFU;
            m_queues[i].uid    = creds != nullptr ? creds->euid : 0U;
            m_queues[i].gid    = creds != nullptr ? creds->egid : 0U;
            m_queues[i].ctime  = nowSec;
            return static_cast<int64_t>(i);
        }
        return victorios::abi::kErrNoSpc;
    }

    /// @brief Search active semaphore sets for `key` and validate creation and `DAC` rules.
    /// @param key Non-zero System V key.
    /// @param nsems Requested minimum semaphore count.
    /// @param flags Open/creation flags.
    /// @param creds Optional caller credentials.
    /// @return Matching semaphore set index, negative errno, or `kErrMissKey`.
    int64_t lookupExistingSemSet(
        int32_t key, int32_t nsems, int32_t flags, const ProcessCredentials* creds) const noexcept
    {
        for (size_t i = 0U; i < kMaxSysvSemSets; ++i) {
            if (!m_sems[i].active || (m_sems[i].key != key))
                continue;
            if ((static_cast<unsigned int>(flags)
                    & (static_cast<unsigned int>(kIpcCreat) | static_cast<unsigned int>(kIpcExcl)))
                == (static_cast<unsigned int>(kIpcCreat) | static_cast<unsigned int>(kIpcExcl)))
                return victorios::abi::kErrExist;
            if (nsems > static_cast<int32_t>(m_sems[i].nsems))
                return victorios::abi::kErrInvalidArg;
            if (!hasObjectAccess(m_sems[i], creds, SysvSemMsgOps::ipcAccessMaskFromFlags(flags)))
                return victorios::abi::kErrPermission;
            return static_cast<int64_t>(i);
        }
        return kErrMissKey;
    }

    /// @brief Allocate and initialise a fresh semaphore set slot.
    /// @param key System V key.
    /// @param nsems Number of semaphores in the set.
    /// @param flags Permission bits.
    /// @param nowSec Current monotonic epoch second.
    /// @param creds Optional creator credentials.
    /// @return Semaphore set identifier, or `kErrNoSpc`.
    int64_t allocateSemSet(
        int32_t key, int32_t nsems, int32_t flags, int64_t nowSec, const ProcessCredentials* creds) noexcept
    {
        for (size_t i = 0U; i < kMaxSysvSemSets; ++i) {
            if (m_sems[i].active)
                continue;
            m_sems[i]        = SysvSemSet {};
            m_sems[i].active = true;
            m_sems[i].key    = key;
            m_sems[i].mode   = static_cast<uint32_t>(flags) & 0x1FFU;
            m_sems[i].uid    = creds != nullptr ? creds->euid : 0U;
            m_sems[i].gid    = creds != nullptr ? creds->egid : 0U;
            m_sems[i].nsems  = static_cast<uint16_t>(nsems);
            m_sems[i].ctime  = nowSec;
            return static_cast<int64_t>(i);
        }
        return victorios::abi::kErrNoSpc;
    }

    /// @brief Search active shared memory segments for `key` and validate creation and `DAC` rules.
    /// @param key Non-zero System V key.
    /// @param sizeBytes Requested minimum segment size.
    /// @param flags Open/creation flags.
    /// @param creds Optional caller credentials.
    /// @return Matching segment identifier, negative errno, or `kErrMissKey`.
    int64_t lookupExistingShm(
        int32_t key, uint64_t sizeBytes, int32_t flags, const ProcessCredentials* creds) const noexcept
    {
        for (size_t i = 0U; i < kMaxSysvShmSegs; ++i) {
            if (!m_shms[i].active || (m_shms[i].key != key))
                continue;
            if ((static_cast<unsigned int>(flags)
                    & (static_cast<unsigned int>(kIpcCreat) | static_cast<unsigned int>(kIpcExcl)))
                == (static_cast<unsigned int>(kIpcCreat) | static_cast<unsigned int>(kIpcExcl)))
                return victorios::abi::kErrExist;
            if (sizeBytes > m_shms[i].sizeBytes)
                return victorios::abi::kErrInvalidArg;
            if (!hasObjectAccess(m_shms[i], creds, SysvSemMsgOps::ipcAccessMaskFromFlags(flags)))
                return victorios::abi::kErrPermission;
            return static_cast<int64_t>(i);
        }
        return kErrMissKey;
    }

    /// @brief Allocate and initialise a fresh shared memory segment slot.
    /// @param key System V key.
    /// @param sizeBytes Segment size in bytes.
    /// @param flags Permission bits.
    /// @param ctx Creator process context.
    /// @return Segment identifier, or `kErrNoSpc`.
    int64_t allocateShm(int32_t key, uint64_t sizeBytes, int32_t flags, const CallerContext& ctx) noexcept
    {
        for (size_t i = 0U; i < kMaxSysvShmSegs; ++i) {
            if (m_shms[i].active)
                continue;
            m_shms[i]           = SysvShmSeg {};
            m_shms[i].active    = true;
            m_shms[i].key       = key;
            m_shms[i].mode      = static_cast<uint32_t>(flags) & 0x1FFU;
            m_shms[i].uid       = ctx.creds != nullptr ? ctx.creds->euid : 0U;
            m_shms[i].gid       = ctx.creds != nullptr ? ctx.creds->egid : 0U;
            m_shms[i].sizeBytes = sizeBytes;
            m_shms[i].cpid      = ctx.callerPid;
            m_shms[i].ctime     = ctx.nowSec;
            return static_cast<int64_t>(i);
        }
        return victorios::abi::kErrNoSpc;
    }

    /// @brief Record one shared memory attach operation after checking access permissions.
    /// @param seg Target shared memory segment.
    /// @param modeArg Attach flags (`SHM_RDONLY` is `010000`).
    /// @param ioSeg Output metadata snapshot.
    /// @param ctx Calling process context.
    /// @return Zero on success, or `kErrPermission`.
    static int64_t shmctlAttach(SysvShmSeg& seg, uint32_t modeArg, SysvShmSeg& ioSeg, const CallerContext& ctx) noexcept
    {
        const bool rdOnly   = (modeArg & 0x1000U) != 0U;
        const uint32_t need = rdOnly ? kAccessRead : (kAccessRead | kAccessWrite);
        if (!hasObjectAccess(seg, ctx.creds, need))
            return victorios::abi::kErrPermission;
        ++seg.nattch;
        seg.lpid  = ctx.callerPid;
        seg.atime = ctx.nowSec;
        ioSeg     = seg;
        return 0LL;
    }

    /// @brief Fixed array of System V message queues.
    SysvMsgQueue m_queues[kMaxSysvQueues] {};
    /// @brief Fixed array of System V semaphore sets.
    SysvSemSet m_sems[kMaxSysvSemSets] {};
    /// @brief Fixed array of System V shared memory metadata entries.
    SysvShmSeg m_shms[kMaxSysvShmSegs] {};
};

} // namespace victorios::sys
