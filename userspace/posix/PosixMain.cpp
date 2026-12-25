#include "PosixInternal.hpp"

/// @brief Execute the shared-read fast path for `GetPid`, `GetPpid`, and `GetCreds`.
/// @param op Incoming POSIX operation opcode.
/// @param req Incoming IPC request message.
/// @param rep Outgoing IPC reply message.
/// @return True when the fast path handled the request.
static bool tryFastReadOp(
    victorios::ipc::PosixOp op, const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep) noexcept
{
    if ((op != victorios::ipc::PosixOp::GetCreds) && (op != victorios::ipc::PosixOp::GetPid)
        && (op != victorios::ipc::PosixOp::GetPpid)) {
        return false;
    }
    PosixServerState& st                       = posixState();
    victorios::ipc::SharedIpcBuffer* clientBuf = st.defaultClientBuf;
    bool isM6Caller                            = false;
    victorios::sys::ScopedReadLock<victorios::user::ServerFutexPolicy> readGuard(st.procsLock);
    victorios::sys::ProcessEntry* proc = resolveCallerProcess(req, clientBuf, isM6Caller);
    if ((proc == nullptr) || (proc->state != victorios::sys::ProcessState::Running)) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return true;
    }
    if (op == victorios::ipc::PosixOp::GetPid) {
        rep.regs[0] = static_cast<uint64_t>(proc->pid);
        return true;
    }
    if (op == victorios::ipc::PosixOp::GetPpid) {
        rep.regs[0] = static_cast<uint64_t>(proc->ppid);
        return true;
    }
    const bool regsOnly = (isM6Caller && (req.regs[1] == 1ULL));
    if (!regsOnly && (clientBuf == nullptr)) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return true;
    }
    if (!regsOnly)
        copyFromObject(clientBuf->data, proc->creds);
    rep.regs[0] = 0ULL;
    rep.regs[1] = static_cast<uint64_t>(sizeof(victorios::sys::ProcessCredentials));
    rep.regs[2] = (static_cast<uint64_t>(proc->creds.euid) << 32U) | static_cast<uint64_t>(proc->creds.uid);
    rep.regs[3] = (static_cast<uint64_t>(proc->creds.egid) << 32U) | static_cast<uint64_t>(proc->creds.gid);
    return true;
}

/// @brief Resolve an unchrooted VFS stat path under the shared reader lock.
/// @param workerId Logical worker index.
/// @param vfsBuf Worker-private VFS IPC buffer.
/// @param req Incoming IPC request message.
/// @param outClientBuf Output caller IPC buffer pointer.
/// @param outCopied Output byte length written into `vfsBuf->path`.
/// @return True when the request qualifies for parallel VFS `Stat`.
static bool prepareFastStatPath(uint32_t workerId, victorios::ipc::SharedIpcBuffer* vfsBuf,
    const victorios::ipc::IpcMessage& req, victorios::ipc::SharedIpcBuffer*& outClientBuf, size_t& outCopied) noexcept
{
    PosixServerState& st = posixState();
    bool isM6Caller      = false;
    victorios::sys::ScopedReadLock<victorios::user::ServerFutexPolicy> readGuard(st.procsLock);
    victorios::sys::ProcessEntry* proc = resolveCallerProcess(req, outClientBuf, isM6Caller);
    if ((proc == nullptr) || (proc->state != victorios::sys::ProcessState::Running) || (outClientBuf == nullptr)
        || (vfsBuf == nullptr)) {
        return false;
    }
    const size_t rootLen = boundedLength(proc->rootDir, victorios::sys::kMaxCwdLen);
    if ((rootLen != 1U) || (proc->rootDir[0] != '/') || st.vfsChrootEverUsed || !st.vfsChrootIsRoot)
        return false;
    syncVfsCallerCreds(workerId, *vfsBuf, proc->creds);
    const size_t lenIdx = isM6Caller ? 1U : 0U;
    outCopied           = resolveClientPathToVfs(proc, outClientBuf, static_cast<size_t>(req.regs[lenIdx]), vfsBuf);
    if (outCopied == 0U)
        return false;
    int32_t procPid   = 0;
    int32_t procFd    = -1;
    int32_t ptsStatId = -1;
    const victorios::types::StringView pathView(vfsBuf->path, outCopied);
    return (victorios::sys::ProcFs::parsePathWithCaller(pathView, proc->pid, procPid, procFd)
               == victorios::sys::ProcPathKind::None)
        && !victorios::sys::PtyTable::parsePtsPath(pathView, ptsStatId);
}

/// @brief Execute the parallel shared-read fast path for `PosixOp::Stat` when unchrooted.
/// @param workerId Logical worker index.
/// @param vfsBuf Worker-private VFS IPC buffer.
/// @param vfsEp Worker-private VFS endpoint slot.
/// @param req Incoming IPC request message.
/// @param rep Outgoing IPC reply message.
/// @return True when the fast path handled the request.
static bool tryFastStatOp(uint32_t workerId, victorios::ipc::SharedIpcBuffer* vfsBuf, uint32_t vfsEp,
    const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep) noexcept
{
    victorios::ipc::SharedIpcBuffer* clientBuf = posixState().defaultClientBuf;
    size_t statCopied                          = 0U;
    if (!prepareFastStatPath(workerId, vfsBuf, req, clientBuf, statCopied))
        return false;
    victorios::ipc::IpcMessage vReq { };
    victorios::ipc::IpcMessage vRep { };
    vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Stat);
    vReq.regs[0] = static_cast<uint64_t>(statCopied);
    if (victorios::user::sysIpcCallFast(vfsEp, &vReq, &vRep) != 0LL) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return true;
    }
    if (static_cast<int64_t>(vRep.regs[0]) == 0LL)
        copySpan(clientBuf->data, vfsBuf->data, sizeof(victorios::ipc::StatExtMeta));
    rep.regs[0] = vRep.regs[0];
    rep.regs[1] = vRep.regs[1];
    rep.regs[2] = vRep.regs[2];
    rep.regs[3] = vRep.regs[3];
    return true;
}

/// @brief Dispatch one validated POSIX request under the exclusive server lock.
/// @param op Incoming POSIX operation opcode.
/// @param ctx Active request context.
static void dispatchPosixOp(victorios::ipc::PosixOp op, RequestContext& ctx) noexcept
{
    if (dispatchFdOp(op, ctx) || dispatchFsOp(op, ctx) || dispatchProcOp(op, ctx) || dispatchPipePtyOp(op, ctx)
        || dispatchNetOp(op, ctx) || dispatchIpcOp(op, ctx) || dispatchProcFsMiscOp(op, ctx)) {
        return;
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoSys);
}

/// @brief Validate caller authorisation for `op` under the exclusive server lock.
/// @param op Incoming POSIX operation opcode.
/// @param req Incoming IPC request message.
/// @param proc Resolved caller process entry, or `nullptr`.
/// @param isM6Caller True for badged pooled-client callers.
/// @return True when the caller can proceed with `op`.
static bool authorizeWorkerCaller(victorios::ipc::PosixOp op, const victorios::ipc::IpcMessage& req,
    const victorios::sys::ProcessEntry* proc, bool isM6Caller) noexcept
{
    if (op == victorios::ipc::PosixOp::Shutdown) {
        const victorios::sys::ProcessEntry* initProc = posixState().procs.findProcess(1);
        const bool initRoot
            = (isM6Caller && (req.badge == 0x100ULL) && (initProc != nullptr) && initProc->creds.isRoot());
        const bool callerRoot
            = ((proc != nullptr) && (proc->state == victorios::sys::ProcessState::Running) && proc->creds.isRoot());
        return callerRoot || initRoot;
    }
    if ((op == victorios::ipc::PosixOp::RegisterTid) && isM6Caller && (proc == nullptr))
        return true;
    return (proc != nullptr) && (proc->state == victorios::sys::ProcessState::Running);
}

/// @brief Handle one incoming IPC message for worker `workerId`.
/// @param workerId Logical worker index.
/// @param req Incoming IPC request message.
/// @param rep Outgoing IPC reply message.
static void handleWorkerRequest(
    uint32_t workerId, const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep) noexcept
{
    PosixServerState& st                    = posixState();
    victorios::ipc::SharedIpcBuffer* vfsBuf = st.workerVfsBufs[workerId];
    victorios::ipc::SharedIpcBuffer* netBuf = st.workerNetBufs[workerId];
    const uint32_t vfsEp                    = kWorkerVfsEpSlots[workerId];

    rep.label                        = req.label;
    const victorios::ipc::PosixOp op = static_cast<victorios::ipc::PosixOp>(req.label);
    if (tryFastReadOp(op, req, rep))
        return;
    if ((op == victorios::ipc::PosixOp::Stat) && tryFastStatOp(workerId, vfsBuf, vfsEp, req, rep))
        return;

    victorios::sys::ScopedWriteLock<victorios::user::ServerFutexPolicy> writeGuard(st.procsLock);
    st.activeVfsEp      = vfsEp;
    st.activeNetEp      = kWorkerNetEpSlots[workerId];
    st.activeScratchCap = kPosixScratchCapSlot + workerId;

    victorios::ipc::SharedIpcBuffer* clientBuf = st.defaultClientBuf;
    bool isM6Caller                            = false;
    victorios::sys::ProcessEntry* proc         = resolveCallerProcess(req, clientBuf, isM6Caller);
    if (!authorizeWorkerCaller(op, req, proc, isM6Caller)) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    if (proc != nullptr) {
        syncVfsCallerCreds(workerId, *vfsBuf, proc->creds);
        syncVfsChroot(vfsBuf, proc);
    }
    RequestContext ctx { req, rep, proc, clientBuf, vfsBuf, netBuf, workerId, isM6Caller };
    dispatchPosixOp(op, ctx);
}

/// @brief Execute the `posix.elf` request loop for logical worker `workerId`.
/// @param workerId Worker index in `[0..kMaxServerWorkers-1]`.
[[noreturn]] static void posixWorkerLoop(uint32_t workerId) noexcept
{
    const uint32_t scratchCap = kPosixScratchCapSlot + workerId;
    bool hasPendingReply      = false;
    victorios::ipc::IpcMessage pendingRep { };
    for (;;) {
        victorios::ipc::IpcMessage req { };
        if (hasPendingReply) {
            if (pendingRep.transferCapSlot == scratchCap) {
                if (victorios::user::sysIpcReply(&pendingRep) != 0LL)
                    victorios::user::sysExit(3LL);
                (void)victorios::user::sysCapRevoke(scratchCap);
                if (victorios::user::sysIpcReceive(1U, &req) != 0LL)
                    victorios::user::sysExit(2LL);
            } else if (victorios::user::sysIpcReplyRecvFast(1U, &pendingRep, &req) != 0LL) {
                victorios::user::sysExit(2LL);
            }
        } else if (victorios::user::sysIpcReceive(1U, &req) != 0LL) {
            victorios::user::sysExit(2LL);
        }
        // else: intentionally unhandled
        victorios::ipc::IpcMessage rep { };
        handleWorkerRequest(workerId, req, rep);
        pendingRep      = rep;
        hasPendingReply = true;
    }
}

/// @brief Entry trampoline for `posix.elf` worker thread `1`.
[[noreturn]] static void posixWorkerEntry1() noexcept
{
    posixWorkerLoop(1U);
}

/// @brief Entry trampoline for `posix.elf` worker thread `2`.
[[noreturn]] static void posixWorkerEntry2() noexcept
{
    posixWorkerLoop(2U);
}

/// @brief Entry trampoline for `posix.elf` worker thread `3`.
[[noreturn]] static void posixWorkerEntry3() noexcept
{
    posixWorkerLoop(3U);
}

/// @brief Map shared IPC buffers for workers and pooled clients during startup.
static void mapServerIpcBuffers() noexcept
{
    if ((victorios::user::sysMapFrame(3U, victorios::ipc::kClientPosixBufAddr, true) != 0LL)
        || (victorios::user::sysMapFrame(4U, victorios::ipc::kPosixVfsBufAddr, true) != 0LL)
        || (victorios::user::sysMapFrame(6U, victorios::ipc::kPosixNetBufAddr, true) != 0LL)) {
        victorios::user::sysExit(1LL);
    }
    PosixServerState& st = posixState();
    st.defaultClientBuf  = __builtin_bit_cast(
        victorios::ipc::SharedIpcBuffer*, static_cast<uintptr_t>(victorios::ipc::kClientPosixBufAddr));
    st.workerVfsBufs[0] = __builtin_bit_cast(
        victorios::ipc::SharedIpcBuffer*, static_cast<uintptr_t>(victorios::ipc::kPosixVfsBufAddr));
    st.workerNetBufs[0] = __builtin_bit_cast(
        victorios::ipc::SharedIpcBuffer*, static_cast<uintptr_t>(victorios::ipc::kPosixNetBufAddr));
    for (size_t w = 0U; w < victorios::ipc::kMaxServerWorkers - 1U; ++w) {
        const uint32_t idx   = static_cast<uint32_t>(w);
        const uint64_t vAddr = victorios::ipc::kPosixVfsWorkerBufBase
            + static_cast<uint64_t>(w) * sizeof(victorios::ipc::SharedIpcBuffer);
        const uint64_t nAddr = victorios::ipc::kPosixNetWorkerBufBase
            + static_cast<uint64_t>(w) * sizeof(victorios::ipc::SharedIpcBuffer);
        st.workerVfsBufs[w + 1U] = victorios::user::sysMapFrame(195U + idx, vAddr, true) == 0LL
            ? __builtin_bit_cast(victorios::ipc::SharedIpcBuffer*, static_cast<uintptr_t>(vAddr))
            : st.workerVfsBufs[0];
        st.workerNetBufs[w + 1U] = victorios::user::sysMapFrame(201U + idx, nAddr, true) == 0LL
            ? __builtin_bit_cast(victorios::ipc::SharedIpcBuffer*, static_cast<uintptr_t>(nAddr))
            : st.workerNetBufs[0];
    }
    for (size_t s = 0U; s < kMaxPosixClientSlots; ++s) {
        const uint64_t addr
            = victorios::ipc::kPosixClientPoolBase + static_cast<uint64_t>(s) * sizeof(victorios::ipc::SharedIpcBuffer);
        if (victorios::user::sysMapFrame(static_cast<uint32_t>(10U + s), addr, true) == 0LL) {
            st.clientPoolBufs[s] = __builtin_bit_cast(victorios::ipc::SharedIpcBuffer*, static_cast<uintptr_t>(addr));
        }
    }
}

/// @brief Spawn pinned worker threads on additional online CPUs.
static void spawnPosixWorkers() noexcept
{
    uint32_t onlineCpus = 1U;
    victorios::abi::VdsoSnapshot vdsoSnap { };
    const volatile victorios::abi::VdsoClockData* vdso = __builtin_bit_cast(
        const volatile victorios::abi::VdsoClockData*, static_cast<uintptr_t>(victorios::mm::kUserVdsoPageAddr));
    if (victorios::abi::readVdsoSnapshot(vdso, vdsoSnap) && (vdsoSnap.onlineCpus > 1U))
        onlineCpus = vdsoSnap.onlineCpus;
    const uint32_t workerCount                                     = onlineCpus > victorios::ipc::kMaxServerWorkers
        ? static_cast<uint32_t>(victorios::ipc::kMaxServerWorkers)
        : onlineCpus;
    const uint64_t entries[victorios::ipc::kMaxServerWorkers - 1U] = {
        __builtin_bit_cast(uint64_t, &posixWorkerEntry1),
        __builtin_bit_cast(uint64_t, &posixWorkerEntry2),
        __builtin_bit_cast(uint64_t, &posixWorkerEntry3),
    };
    constexpr uint64_t kPosixWorkerStackBytes = 131072ULL;
    PosixServerState& st                      = posixState();
    for (uint32_t w = 1U; w < workerCount; ++w) {
        if ((st.workerVfsBufs[w] != st.workerVfsBufs[0]) && (st.workerNetBufs[w] != st.workerNetBufs[0])) {
            const int64_t stackBase = victorios::user::sysVmMap(0ULL, kPosixWorkerStackBytes, 3ULL);
            if (stackBase > 0LL) {
                const uint64_t stackTop = static_cast<uint64_t>(stackBase) + kPosixWorkerStackBytes - 8ULL;
                (void)victorios::user::sysProcSpawnPinned(entries[w - 1U], stackTop, 0ULL, w);
            }
        }
    }
}

/// @brief Ring-3 entry point for the POSIX personality server (`posix.elf`).
extern "C" __attribute__((no_stack_protector)) [[noreturn]] void posixServerEntry()
{
    victorios::user::initServerStackGuard();
    mapServerIpcBuffers();

    PosixServerState& st = posixState();
    st.consoleTermios    = victorios::sys::PtyTermios::defaults();
    (void)st.procs.createInitProcess();
    st.sysv.reset();
    {
        victorios::ipc::IpcMessage initReq { };
        victorios::ipc::IpcMessage initRep { };
        initReq.label = 0x1100ULL;
        (void)victorios::user::sysIpcCallFast(7U, &initReq, &initRep);
    }
    spawnPosixWorkers();
    posixWorkerLoop(0U);
}
