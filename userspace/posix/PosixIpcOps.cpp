#include "PosixInternal.hpp"

/// @brief Record a process's reference to an opened POSIX message queue slot.
/// @param proc Calling process entry.
/// @param rc Queue slot index returned by `mqOpen`.
/// @param mqMask Requested read/write access mask.
/// @return Slot index on success, or `kErrMFile` when reference count overflows.
/// @satisfies VICTORIOS-SRV-POSIX-001-13
static int64_t recordProcessMqOpen(victorios::sys::ProcessEntry& proc, int64_t rc, uint32_t mqMask) noexcept
{
    if ((rc < 0LL) || (static_cast<size_t>(rc) >= victorios::sys::kProcessMaxMqs))
        return rc;
    PosixServerState& st = posixState();
    const size_t slotIdx = static_cast<size_t>(rc);
    const uint64_t gen   = st.posixMqs.mqGeneration(static_cast<int32_t>(rc));
    if ((proc.mqOpenRefs[slotIdx] > 0U) && (proc.mqOpenGen[slotIdx] != gen)) {
        proc.mqOpenRefs[slotIdx]   = 0U;
        proc.mqAccessMask[slotIdx] = 0U;
    }
    if (proc.mqOpenRefs[slotIdx] >= 0xFFFFU) {
        (void)st.posixMqs.mqClose(static_cast<int32_t>(rc));
        return victorios::abi::kErrMFile;
    }
    ++proc.mqOpenRefs[slotIdx];
    proc.mqOpenGen[slotIdx] = gen;
    proc.mqAccessMask[slotIdx] |= static_cast<unsigned int>(static_cast<uint8_t>(mqMask));
    return rc;
}

/// @brief Handle `PosixOp::MqOpen`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-13
static void handleMqOpen(RequestContext& ctx) noexcept
{
    const bool create     = (ctx.req.regs[2] & 0x40ULL) != 0ULL;
    const uint32_t mqAcc  = static_cast<uint32_t>(ctx.req.regs[2]) & 3U;
    const uint32_t mqMask = (mqAcc == 2U)
        ? (victorios::sys::kAccessRead | victorios::sys::kAccessWrite)
        : ((mqAcc == 1U) ? victorios::sys::kAccessWrite : victorios::sys::kAccessRead);
    victorios::sys::PosixMqAttr attr {};
    if (create && (ctx.clientBuf != nullptr))
        copyToObject(attr, ctx.clientBuf->data);
    int64_t rc      = posixState().posixMqs.mqOpen(victorios::sys::PosixMqTable::OpenParams {
        .name       = ctx.clientBuf != nullptr ? ctx.clientBuf->path : nullptr,
        .create     = create,
        .excl       = (ctx.req.regs[2] & 0x80ULL) != 0ULL,
        .mode       = static_cast<uint32_t>(ctx.req.regs[3]),
        .attr       = create ? &attr : nullptr,
        .creds      = &ctx.proc->creds,
        .accessMask = mqMask,
    });
    rc              = recordProcessMqOpen(*ctx.proc, rc, mqMask);
    ctx.rep.regs[0] = static_cast<uint64_t>(rc);
    ctx.rep.regs[1] = rc >= 0LL ? static_cast<uint64_t>(rc) : 0ULL;
}

/// @brief Handle `PosixOp::MqClose`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-13
static void handleMqClose(RequestContext& ctx) noexcept
{
    const int32_t id = static_cast<int32_t>(ctx.req.regs[1]);
    if (!hasValidMqRef(*ctx.proc, id)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    const size_t slotIdx = static_cast<size_t>(id);
    --ctx.proc->mqOpenRefs[slotIdx];
    if (ctx.proc->mqOpenRefs[slotIdx] == 0U) {
        ctx.proc->mqOpenGen[slotIdx]    = 0ULL;
        ctx.proc->mqAccessMask[slotIdx] = 0U;
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(posixState().posixMqs.mqClose(id, ctx.proc->pid));
}

/// @brief Handle `PosixOp::MqUnlink`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-13
static void handleMqUnlink(RequestContext& ctx) noexcept
{
    ctx.rep.regs[0] = static_cast<uint64_t>(
        posixState().posixMqs.mqUnlink(ctx.clientBuf != nullptr ? ctx.clientBuf->path : nullptr, &ctx.proc->creds));
}

/// @brief Handle `PosixOp::MqSend`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-13
static void handleMqSend(RequestContext& ctx) noexcept
{
    const int32_t id = static_cast<int32_t>(ctx.req.regs[1]);
    if (!hasValidMqRef(*ctx.proc, id)
        || ((ctx.proc->mqAccessMask[static_cast<size_t>(id)] & victorios::sys::kAccessWrite) == 0U)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    const uint32_t prio  = static_cast<uint32_t>(ctx.req.regs[2]);
    const size_t len     = static_cast<size_t>(ctx.req.regs[3]);
    const size_t bounded = len < victorios::sys::kMaxPosixMqMsgBytes ? len : victorios::sys::kMaxPosixMqMsgBytes;
    PosixServerState& st = posixState();
    const int64_t rc     = st.posixMqs.mqSend(id, prio, ctx.clientBuf->data, bounded);
    ctx.rep.regs[0]      = static_cast<uint64_t>(rc);
    if (rc == 0LL) {
        int32_t notifyPid = 0;
        int32_t notifySig = 0;
        if (st.posixMqs.takeNotify(id, notifyPid, notifySig) && (notifySig > 0) && (notifySig < 32)) {
            victorios::sys::ProcessEntry* target = st.procs.findProcess(notifyPid);
            if ((target != nullptr) && (target->state == victorios::sys::ProcessState::Running)) {
                if (target->kernelTid != 0ULL)
                    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
                    (void)victorios::user::sysKillTid(target->kernelTid, static_cast<uint32_t>(notifySig));
                (void)st.procs.sendSignal(notifyPid, static_cast<uint32_t>(notifySig));
            }
        }
    }
}

/// @brief Handle `PosixOp::MqRecv`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-13
static void handleMqRecv(RequestContext& ctx) noexcept
{
    const int32_t id = static_cast<int32_t>(ctx.req.regs[1]);
    if (!hasValidMqRef(*ctx.proc, id)
        || ((ctx.proc->mqAccessMask[static_cast<size_t>(id)] & victorios::sys::kAccessRead) == 0U)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    const size_t cap     = static_cast<size_t>(ctx.req.regs[2]);
    const size_t bounded = cap < victorios::ipc::kIpcPayloadMax ? cap : victorios::ipc::kIpcPayloadMax;
    size_t outLen        = 0U;
    uint32_t outPrio     = 0U;
    const int64_t rc     = posixState().posixMqs.mqRecv(id, ctx.clientBuf->data, bounded, outLen, outPrio);
    ctx.rep.regs[0]      = static_cast<uint64_t>(rc);
    ctx.rep.regs[1]      = static_cast<uint64_t>(outLen);
    ctx.rep.regs[2]      = static_cast<uint64_t>(outPrio);
}

/// @brief Handle `PosixOp::MqGetAttr`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-13
static void handleMqGetAttr(RequestContext& ctx) noexcept
{
    const int32_t id = static_cast<int32_t>(ctx.req.regs[1]);
    if (!hasValidMqRef(*ctx.proc, id)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    victorios::sys::PosixMqAttr attr {};
    const int64_t rc = posixState().posixMqs.mqGetAttr(id, attr);
    if ((rc == 0LL) && (ctx.clientBuf != nullptr))
        copyFromObject(ctx.clientBuf->data, attr);
    ctx.rep.regs[0] = static_cast<uint64_t>(rc);
}

/// @brief Handle `PosixOp::MqSetAttr`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-13
static void handleMqSetAttr(RequestContext& ctx) noexcept
{
    const int32_t id = static_cast<int32_t>(ctx.req.regs[1]);
    if (!hasValidMqRef(*ctx.proc, id)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    victorios::sys::PosixMqAttr attr {};
    copyToObject(attr, ctx.clientBuf->data);
    ctx.rep.regs[0] = static_cast<uint64_t>(posixState().posixMqs.mqSetAttr(id, attr.flags));
}

/// @brief Handle `PosixOp::MqNotify`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-13
static void handleMqNotify(RequestContext& ctx) noexcept
{
    const int32_t id = static_cast<int32_t>(ctx.req.regs[1]);
    if (!hasValidMqRef(*ctx.proc, id)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(posixState().posixMqs.mqNotify(
        id, ctx.proc->pid, static_cast<int32_t>(ctx.req.regs[2]), ctx.req.regs[3] != 0ULL));
}

/// @brief Handle `PosixOp::MqWaiter`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-13
static void handleMqWaiter(RequestContext& ctx) noexcept
{
    const int32_t id = static_cast<int32_t>(ctx.req.regs[1]);
    if (!hasValidMqRef(*ctx.proc, id)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(posixState().posixMqs.mqWaiter(id, static_cast<int64_t>(ctx.req.regs[2])));
}

/// @brief Allocate and attach a shared futex backing page for semaphore `id` on first use.
/// @param id Semaphore table index.
/// @satisfies VICTORIOS-SRV-POSIX-001-43
static void ensureSemSharedBacking(int32_t id) noexcept
{
    PosixServerState& st = posixState();
    if (st.posixSems.semBacking(id) != 0ULL)
        return;
    int32_t curValue = 0;
    (void)st.posixSems.semGetValue(id, curValue);
    const int64_t mapped = victorios::user::sysVmMap(0ULL, 4096ULL, 3ULL);
    if (mapped <= 0LL)
        return;
    const uint32_t semSlot = kPosixSemCapSlotBase + static_cast<uint32_t>(id);
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
    (void)victorios::user::sysCapRevoke(semSlot);
    if (victorios::user::sysVmCreateSharedCap(static_cast<uint64_t>(mapped), 1ULL, semSlot) == 0LL) {
        int32_t* page = __builtin_bit_cast(int32_t*, static_cast<uintptr_t>(mapped));
        page[0]       = curValue;
        page[1]       = 0;
        (void)st.posixSems.semAttachBacking(id, static_cast<uint64_t>(mapped), curValue);
    } else {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
        (void)victorios::user::sysVmUnmap(static_cast<uint64_t>(mapped), 4096ULL);
    }
}

/// @brief Handle `PosixOp::SemOpen`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-43
static void handleSemOpen(RequestContext& ctx) noexcept
{
    PosixServerState& st = posixState();
    int64_t rc           = st.posixSems.semOpen(victorios::sys::PosixSemTable::OpenParams {
        .name       = ctx.clientBuf != nullptr ? ctx.clientBuf->path : nullptr,
        .create     = (ctx.req.regs[2] & 0x40ULL) != 0ULL,
        .excl       = (ctx.req.regs[2] & 0x80ULL) != 0ULL,
        .mode       = static_cast<uint32_t>(ctx.req.regs[3] & 0xFFFFULL),
        .value      = static_cast<uint32_t>(ctx.req.regs[3] >> 16U),
        .creds      = &ctx.proc->creds,
        .accessMask = victorios::sys::kSemOpenAccessMask,
    });
    if ((rc >= 0LL) && (static_cast<size_t>(rc) < victorios::sys::kProcessMaxSems)) {
        const size_t slotIdx = static_cast<size_t>(rc);
        const uint64_t gen   = st.posixSems.semGeneration(static_cast<int32_t>(rc));
        if ((ctx.proc->semOpenRefs[slotIdx] > 0U) && (ctx.proc->semOpenGen[slotIdx] != gen))
            ctx.proc->semOpenRefs[slotIdx] = 0U;
        if (ctx.proc->semOpenRefs[slotIdx] >= 0xFFFFU) {
            (void)st.posixSems.semClose(static_cast<int32_t>(rc));
            rc = victorios::abi::kErrMFile;
        } else {
            ++ctx.proc->semOpenRefs[slotIdx];
            ctx.proc->semOpenGen[slotIdx] = gen;
        }
    }
    if (rc >= 0LL)
        ensureSemSharedBacking(static_cast<int32_t>(rc));
    ctx.rep.regs[0] = static_cast<uint64_t>(rc);
    ctx.rep.regs[1] = rc >= 0LL ? static_cast<uint64_t>(rc) : 0ULL;
}

/// @brief Handle `PosixOp::SemInfo`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-43
static void handleSemInfo(RequestContext& ctx) noexcept
{
    const int32_t id = static_cast<int32_t>(ctx.req.regs[1]);
    if (!hasValidSemRef(*ctx.proc, id)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    PosixServerState& st   = posixState();
    const uint64_t backing = st.posixSems.semBacking(id);
    if ((backing == 0ULL) || (static_cast<size_t>(id) >= victorios::sys::kMaxPosixSems)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    int32_t curValue = 0;
    (void)st.posixSems.semGetValue(id, curValue);
    if (!attachReplySharedCap(ctx.rep, kPosixSemCapSlotBase + static_cast<uint32_t>(id), true)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    ctx.rep.regs[0] = 0ULL;
    ctx.rep.regs[1] = 1ULL;
    ctx.rep.regs[2] = static_cast<uint64_t>(static_cast<int64_t>(curValue));
}

/// @brief Handle `PosixOp::SemClose`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-43
static void handleSemClose(RequestContext& ctx) noexcept
{
    const int32_t id = static_cast<int32_t>(ctx.req.regs[1]);
    if (!hasValidSemRef(*ctx.proc, id)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    const size_t slotIdx = static_cast<size_t>(id);
    --ctx.proc->semOpenRefs[slotIdx];
    if (ctx.proc->semOpenRefs[slotIdx] == 0U)
        ctx.proc->semOpenGen[slotIdx] = 0ULL;
    PosixServerState& st      = posixState();
    const uint64_t oldBacking = st.posixSems.semBacking(id);
    const int64_t rc          = st.posixSems.semClose(id);
    if ((rc == 0LL) && (oldBacking != 0ULL) && (st.posixSems.semBacking(id) == 0ULL)) {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
        (void)victorios::user::sysCapRevoke(kPosixSemCapSlotBase + static_cast<uint32_t>(id));
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
        (void)victorios::user::sysVmUnmap(oldBacking, 4096ULL);
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(rc);
}

/// @brief Handle `PosixOp::SemUnlink`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-43
static void handleSemUnlink(RequestContext& ctx) noexcept
{
    PosixServerState& st = posixState();
    uint64_t oldBackings[victorios::sys::kMaxPosixSems] {};
    for (size_t i = 0U; i < victorios::sys::kMaxPosixSems; ++i)
        oldBackings[i] = st.posixSems.semBacking(static_cast<int32_t>(i));
    const int64_t rc
        = st.posixSems.semUnlink(ctx.clientBuf != nullptr ? ctx.clientBuf->path : nullptr, &ctx.proc->creds);
    if (rc == 0LL) {
        for (size_t i = 0U; i < victorios::sys::kMaxPosixSems; ++i) {
            if ((oldBackings[i] != 0ULL) && (st.posixSems.semBacking(static_cast<int32_t>(i)) == 0ULL)) {
                // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
                (void)victorios::user::sysCapRevoke(kPosixSemCapSlotBase + static_cast<uint32_t>(i));
                // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
                (void)victorios::user::sysVmUnmap(oldBackings[i], 4096ULL);
            }
        }
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(rc);
}

/// @brief Handle `PosixOp::PosixSemCtl`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-43
static void handlePosixSemCtl(RequestContext& ctx) noexcept
{
    const int32_t id = static_cast<int32_t>(ctx.req.regs[1]);
    if (!hasValidSemRef(*ctx.proc, id)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    PosixServerState& st = posixState();
    const int64_t cmd    = static_cast<int64_t>(ctx.req.regs[2]);
    if (cmd == 1LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(st.posixSems.semWait(id, 0LL, ctx.req.regs[3] != 0ULL));
    } else if (cmd == 2LL) {
        ctx.rep.regs[0]        = static_cast<uint64_t>(st.posixSems.semPost(id));
        const uint64_t backing = st.posixSems.semBacking(id);
        if (backing != 0ULL) {
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
            (void)victorios::user::rawSyscall3(
                static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWake), backing, 1ULL, 0ULL);
        }
    } else if (cmd == 3LL) {
        int32_t value    = 0;
        const int64_t rc = st.posixSems.semGetValue(id, value);
        ctx.rep.regs[0]  = static_cast<uint64_t>(rc);
        ctx.rep.regs[1]  = static_cast<uint64_t>(static_cast<int64_t>(value));
    } else {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
    }
}

/// @brief Handle `PosixOp::MsgGet`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-43
static void handleMsgGet(RequestContext& ctx) noexcept
{
    ctx.rep.regs[0] = static_cast<uint64_t>(posixState().sysv.msgget(static_cast<int32_t>(ctx.req.regs[1]),
        static_cast<int32_t>(ctx.req.regs[2]), currentEpochSeconds(), &ctx.proc->creds));
}

/// @brief Handle `PosixOp::MsgCtl`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-43
static void handleMsgCtl(RequestContext& ctx) noexcept
{
    victorios::sys::SysvMsgQueue q {};
    q.mode           = static_cast<uint32_t>(ctx.req.regs[3] & 0x1FFULL);
    q.qbytes         = ctx.req.regs[3] >> 16U;
    const int64_t rc = posixState().sysv.msgctl(static_cast<int32_t>(ctx.req.regs[1]),
        static_cast<int32_t>(ctx.req.regs[2]), q, currentEpochSeconds(), &ctx.proc->creds);
    ctx.rep.regs[0]  = static_cast<uint64_t>(rc);
    if ((rc == 0LL) && (static_cast<int32_t>(ctx.req.regs[2]) == victorios::sys::kIpcStat)) {
        ctx.rep.regs[1] = static_cast<uint64_t>(q.mode) | (static_cast<uint64_t>(q.qnum) << 16U)
            | (static_cast<uint64_t>(q.cbytes) << 32U);
        ctx.rep.regs[2] = static_cast<uint64_t>(static_cast<uint32_t>(q.lspid))
            | (static_cast<uint64_t>(static_cast<uint32_t>(q.lrpid)) << 32U);
        ctx.rep.regs[3] = static_cast<uint64_t>(q.stime);
        copyFromObject(ctx.clientBuf->data, q.rtime);
        copyFromObject(ctx.clientBuf->data + 8U, q.ctime);
        copyFromObject(ctx.clientBuf->data + 16U, q.qbytes);
    }
}

/// @brief Handle `PosixOp::MsgSnd`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-43
static void handleMsgSnd(RequestContext& ctx) noexcept
{
    const victorios::sys::SysvIpcTable::CallerContext caller { ctx.proc->pid, currentEpochSeconds(), &ctx.proc->creds };
    ctx.rep.regs[0] = static_cast<uint64_t>(posixState().sysv.msgsnd(static_cast<int32_t>(ctx.req.regs[1]),
        static_cast<int64_t>(ctx.req.regs[2]), ctx.clientBuf->data, static_cast<size_t>(ctx.req.regs[3]), caller));
}

/// @brief Handle `PosixOp::MsgRcv`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-43
static void handleMsgRcv(RequestContext& ctx) noexcept
{
    const int32_t msqid      = static_cast<int32_t>(ctx.req.regs[1] & 0xFFFFFFFFULL);
    const bool allowTruncate = (ctx.req.regs[1] >> 32U) != 0ULL;
    const size_t maxBytes    = ctx.req.regs[3] > victorios::ipc::kIpcDataMax ? victorios::ipc::kIpcDataMax
                                                                             : static_cast<size_t>(ctx.req.regs[3]);
    int64_t outType          = 0LL;
    const victorios::sys::SysvIpcTable::MsgRecvArgs rcvArgs { msqid, static_cast<int64_t>(ctx.req.regs[2]),
        ctx.clientBuf->data, maxBytes, allowTruncate };
    const victorios::sys::SysvIpcTable::CallerContext caller { ctx.proc->pid, currentEpochSeconds(), &ctx.proc->creds };
    const int64_t rc = posixState().sysv.msgrcv(rcvArgs, outType, caller);
    ctx.rep.regs[0]  = static_cast<uint64_t>(rc);
    ctx.rep.regs[1]  = static_cast<uint64_t>(outType);
}

/// @brief Handle `PosixOp::SemGet`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-44
static void handleSemGet(RequestContext& ctx) noexcept
{
    ctx.rep.regs[0] = static_cast<uint64_t>(
        posixState().sysv.semget(static_cast<int32_t>(ctx.req.regs[1]), static_cast<int32_t>(ctx.req.regs[2]),
            static_cast<int32_t>(ctx.req.regs[3]), currentEpochSeconds(), &ctx.proc->creds));
}

/// @brief Handle `PosixOp::SemOp`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-44
static void handleSemOp(RequestContext& ctx) noexcept
{
    const uint16_t semNum = static_cast<uint16_t>(ctx.req.regs[2] & 0xFFFFULL);
    const int16_t op      = static_cast<int16_t>((ctx.req.regs[2] >> 16U) & 0xFFFFULL);
    const int16_t flg     = static_cast<int16_t>(ctx.req.regs[3] & 0xFFFFULL);
    const victorios::sys::SysvIpcTable::CallerContext caller { ctx.proc->pid, currentEpochSeconds(), &ctx.proc->creds };
    ctx.rep.regs[0] = static_cast<uint64_t>(
        posixState().sysv.semop(static_cast<int32_t>(ctx.req.regs[1]), semNum, op, flg, caller));
}

/// @brief Handle `PosixOp::SemCtl`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-44
static void handleSemCtl(RequestContext& ctx) noexcept
{
    const int32_t semid  = static_cast<int32_t>(ctx.req.regs[1] & 0xFFFFFFFFULL);
    const int32_t semNum = static_cast<int32_t>(ctx.req.regs[1] >> 32U);
    const int32_t cmd    = static_cast<int32_t>(ctx.req.regs[2]);
    const int32_t argVal = static_cast<int32_t>(static_cast<int64_t>(ctx.req.regs[3]));
    victorios::sys::SysvSemSet semInfo {};
    const victorios::sys::SysvIpcTable::SemCtlArgs ctlArgs { semid, semNum, cmd, argVal };
    const victorios::sys::SysvIpcTable::CallerContext caller { ctx.proc->pid, currentEpochSeconds(), &ctx.proc->creds };
    const int64_t rc = posixState().sysv.semctl(ctlArgs, semInfo, caller);
    ctx.rep.regs[0]  = static_cast<uint64_t>(rc);
    if ((rc >= 0LL) && (cmd == victorios::sys::kIpcStat)) {
        ctx.rep.regs[1] = static_cast<uint64_t>(semInfo.mode) | (static_cast<uint64_t>(semInfo.nsems) << 16U);
        ctx.rep.regs[2] = static_cast<uint64_t>(semInfo.otime);
        ctx.rep.regs[3] = static_cast<uint64_t>(semInfo.ctime);
    }
}

/// @brief Handle `PosixOp::ShmGet`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-44
static void handleShmGet(RequestContext& ctx) noexcept
{
    PosixServerState& st    = posixState();
    const int32_t callerPid = ctx.proc->pid;
    const victorios::sys::SysvIpcTable::CallerContext caller { callerPid, currentEpochSeconds(), &ctx.proc->creds };
    const int64_t shmid = st.sysv.shmget(
        static_cast<int32_t>(ctx.req.regs[1]), ctx.req.regs[2], static_cast<int32_t>(ctx.req.regs[3]), caller);
    if (shmid >= 0LL) {
        victorios::sys::SysvShmSeg* seg = st.sysv.shmAt(static_cast<int32_t>(shmid));
        if ((seg != nullptr) && (seg->physBase == 0ULL) && (seg->sizeBytes > 0ULL)) {
            const uint64_t maxBytes = static_cast<uint64_t>(kMaxShmPages) * 4096ULL;
            const uint64_t pages    = (seg->sizeBytes + 4095ULL) / 4096ULL;
            const uint64_t capPages = pages <= kMaxSharedInfoPages ? pages : kMaxSharedInfoPages;
            const uint32_t capSlot  = kSysvShmCapSlotBase + static_cast<uint32_t>(shmid);
            int64_t mapped          = 0LL;
            bool ok                 = seg->sizeBytes <= maxBytes;
            if (ok) {
                mapped = victorios::user::sysVmMap(0ULL, pages * 4096ULL, 3ULL);
                // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
                (void)victorios::user::sysCapRevoke(capSlot);
                ok = (mapped > 0LL)
                    && (victorios::user::sysVmCreateSharedCap(static_cast<uint64_t>(mapped), capPages, capSlot) == 0LL);
            }
            if (!ok) {
                if (mapped > 0LL)
                    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
                    (void)victorios::user::sysVmUnmap(static_cast<uint64_t>(mapped), pages * 4096ULL);
                victorios::sys::SysvShmSeg dummy {};
                const victorios::sys::SysvIpcTable::CallerContext rmCtx { callerPid, currentEpochSeconds(), nullptr };
                (void)st.sysv.shmctl(static_cast<int32_t>(shmid), victorios::sys::kIpcRmid, 0U, dummy, rmCtx);
                ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoMem);
                return;
            }
            seg->virtBacking = static_cast<uint64_t>(mapped);
            seg->physBase    = 1ULL;
        }
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(shmid);
}

/// @brief Authorise and release shared backing for a `IPC_RMID` System V shared memory removal.
/// @param shmid Target SysV shared memory identifier.
/// @param creds Caller process credentials.
/// @return Zero when authorised and cleaned up, or negative errno.
/// @satisfies VICTORIOS-SRV-POSIX-001-44
static int64_t prepareRemoveSysvShm(int32_t shmid, const victorios::sys::ProcessCredentials& creds) noexcept
{
    PosixServerState& st = posixState();
    if (!st.sysv.canRemoveShm(shmid, &creds)) {
        return st.sysv.shmAt(shmid) != nullptr ? victorios::abi::kErrPerm : victorios::abi::kErrInvalidArg;
    }
    victorios::sys::SysvShmSeg* oldSeg = st.sysv.shmAt(shmid);
    if ((oldSeg != nullptr) && (oldSeg->virtBacking != 0ULL)) {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
        (void)victorios::user::sysCapRevoke(kSysvShmCapSlotBase + static_cast<uint32_t>(shmid));
        const uint64_t pages = (oldSeg->sizeBytes + 4095ULL) / 4096ULL;
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
        (void)victorios::user::sysVmUnmap(oldSeg->virtBacking, pages * 4096ULL);
    }
    return 0LL;
}

/// @brief Validate `IPC_RMID` or `SHM_DETACH` backing release before `sysv.shmctl`.
/// @param ctx Active request context.
/// @param shmid Target System V shared memory identifier.
/// @param cmd Control command.
/// @param outReleaseOnDetach Output flag set true when final detach releases backing.
/// @return True when caller can proceed into `sysv.shmctl`.
/// @satisfies VICTORIOS-SRV-POSIX-001-44
static bool checkShmCtlPrecondition(RequestContext& ctx, int32_t shmid, int32_t cmd, bool& outReleaseOnDetach) noexcept
{
    PosixServerState& st = posixState();
    outReleaseOnDetach   = false;
    if (cmd == victorios::sys::kIpcRmid) {
        const victorios::sys::SysvShmSeg* preSeg = st.sysv.shmAt(shmid);
        if ((preSeg == nullptr) || !st.sysv.canRemoveShm(shmid, &ctx.proc->creds)) {
            ctx.rep.regs[0]
                = static_cast<uint64_t>(preSeg != nullptr ? victorios::abi::kErrPerm : victorios::abi::kErrInvalidArg);
            return false;
        }
        if (preSeg->nattch == 0ULL) {
            const int64_t rmRc = prepareRemoveSysvShm(shmid, ctx.proc->creds);
            if (rmRc != 0LL) {
                ctx.rep.regs[0] = static_cast<uint64_t>(rmRc);
                return false;
            }
        }
        return true;
    }
    if (cmd == victorios::sys::kShmDetach) {
        const victorios::sys::SysvShmSeg* preSeg = st.sysv.shmAt(shmid);
        outReleaseOnDetach = (preSeg != nullptr) && preSeg->markedRemove && (preSeg->nattch == 1ULL);
    }
    return true;
}

/// @brief Populate `ShmCtl` reply registers and shared capability attachment on `IPC_STAT` or `SHM_ATTACH`.
/// @param ctx Active request context.
/// @param shmid Target System V shared memory identifier.
/// @param cmd Control command.
/// @param seg Snapshot returned by `sysv.shmctl`.
/// @satisfies VICTORIOS-SRV-POSIX-001-44
static void fillShmCtlReply(
    RequestContext& ctx, int32_t shmid, int32_t cmd, const victorios::sys::SysvShmSeg& seg) noexcept
{
    if ((cmd != victorios::sys::kIpcStat) && (cmd != victorios::sys::kShmAttach)) {
        return;
    }
    ctx.rep.regs[1] = static_cast<uint64_t>(seg.mode) | (static_cast<uint64_t>(seg.nattch) << 16U);
    ctx.rep.regs[2] = seg.sizeBytes;
    ctx.rep.regs[3] = static_cast<uint64_t>(static_cast<uint32_t>(seg.cpid))
        | (static_cast<uint64_t>(static_cast<uint32_t>(seg.lpid)) << 32U);
    if (ctx.clientBuf != nullptr) {
        copyFromObject(ctx.clientBuf->data, seg.atime);
        copyFromObject(ctx.clientBuf->data + 8U, seg.dtime);
        copyFromObject(ctx.clientBuf->data + 16U, seg.ctime);
    }
    if ((cmd == victorios::sys::kShmAttach) && (seg.virtBacking != 0ULL) && (seg.sizeBytes > 0ULL)) {
        const uint32_t capSlot = kSysvShmCapSlotBase + static_cast<uint32_t>(shmid);
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
        (void)attachReplySharedCap(ctx.rep, capSlot, (ctx.req.regs[3] & 0x1000ULL) == 0ULL);
    }
}

/// @brief Handle `PosixOp::ShmCtl`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-44
static void handleShmCtl(RequestContext& ctx) noexcept
{
    const int32_t cmd    = static_cast<int32_t>(ctx.req.regs[2]);
    const int32_t shmid  = static_cast<int32_t>(ctx.req.regs[1]);
    bool releaseOnDetach = false;
    if (!checkShmCtlPrecondition(ctx, shmid, cmd, releaseOnDetach)) {
        return;
    }
    uint64_t releaseVirt  = 0ULL;
    uint64_t releasePages = 0ULL;
    if (releaseOnDetach) {
        const victorios::sys::SysvShmSeg* preSeg = posixState().sysv.shmAt(shmid);
        if ((preSeg != nullptr) && (preSeg->virtBacking != 0ULL)) {
            releaseVirt  = preSeg->virtBacking;
            releasePages = (preSeg->sizeBytes + 4095ULL) / 4096ULL;
        }
    }
    victorios::sys::SysvShmSeg seg {};
    const victorios::sys::SysvIpcTable::CallerContext caller { ctx.proc->pid, currentEpochSeconds(), &ctx.proc->creds };
    const int64_t rc = posixState().sysv.shmctl(shmid, cmd, static_cast<uint32_t>(ctx.req.regs[3]), seg, caller);
    if ((rc == 0LL) && releaseOnDetach) {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
        (void)victorios::user::sysCapRevoke(kSysvShmCapSlotBase + static_cast<uint32_t>(shmid));
        if ((releaseVirt != 0ULL) && (releasePages != 0ULL)) {
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
            (void)victorios::user::sysVmUnmap(releaseVirt, releasePages * 4096ULL);
        }
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(rc);
    if (rc == 0LL) {
        fillShmCtlReply(ctx, shmid, cmd, seg);
    }
}

/// @brief Dispatch POSIX message queue, semaphore, and System V IPC operations.
/// @satisfies VICTORIOS-SRV-POSIX-001-44
bool dispatchIpcOp(victorios::ipc::PosixOp op, RequestContext& ctx) noexcept
{
    static constexpr PosixOpRoute kRoutes[] = {
        { victorios::ipc::PosixOp::MqOpen, &handleMqOpen },
        { victorios::ipc::PosixOp::MqClose, &handleMqClose },
        { victorios::ipc::PosixOp::MqUnlink, &handleMqUnlink },
        { victorios::ipc::PosixOp::MqSend, &handleMqSend },
        { victorios::ipc::PosixOp::MqRecv, &handleMqRecv },
        { victorios::ipc::PosixOp::MqGetAttr, &handleMqGetAttr },
        { victorios::ipc::PosixOp::MqSetAttr, &handleMqSetAttr },
        { victorios::ipc::PosixOp::MqNotify, &handleMqNotify },
        { victorios::ipc::PosixOp::MqWaiter, &handleMqWaiter },
        { victorios::ipc::PosixOp::SemOpen, &handleSemOpen },
        { victorios::ipc::PosixOp::SemInfo, &handleSemInfo },
        { victorios::ipc::PosixOp::SemClose, &handleSemClose },
        { victorios::ipc::PosixOp::SemUnlink, &handleSemUnlink },
        { victorios::ipc::PosixOp::PosixSemCtl, &handlePosixSemCtl },
        { victorios::ipc::PosixOp::MsgGet, &handleMsgGet },
        { victorios::ipc::PosixOp::MsgCtl, &handleMsgCtl },
        { victorios::ipc::PosixOp::MsgSnd, &handleMsgSnd },
        { victorios::ipc::PosixOp::MsgRcv, &handleMsgRcv },
        { victorios::ipc::PosixOp::SemGet, &handleSemGet },
        { victorios::ipc::PosixOp::SemOp, &handleSemOp },
        { victorios::ipc::PosixOp::SemCtl, &handleSemCtl },
        { victorios::ipc::PosixOp::ShmGet, &handleShmGet },
        { victorios::ipc::PosixOp::ShmCtl, &handleShmCtl },
    };
    return dispatchOpTable(op, ctx, kRoutes, sizeof(kRoutes) / sizeof(kRoutes[0]));
}
