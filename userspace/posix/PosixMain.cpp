#include "PosixInternal.hpp"
#include "PosixSvcBridgeOps.hpp"

/// @brief Return true when any external mount slot is active.
/// @satisfies POSIX-2024-FD-002-01
bool hasActivePosixMounts() noexcept;
/// @brief Stamp `callerPid` into the reserved tail bytes of `vfsBuf->data`.
/// @satisfies POSIX-2024-FD-002-01
void stampVfsCallerPid(victorios::ipc::SharedIpcBuffer* vfsBuf, int32_t pid) noexcept;

/// @brief Execute the shared-read fast path for `GetPid`, `GetPpid`, and `GetCreds`.
/// @param op Incoming POSIX operation opcode.
/// @param req Incoming IPC request message.
/// @param rep Outgoing IPC reply message.
/// @return True when the fast path handled the request.
/// @satisfies POSIX-2024-FD-002-01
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

/// @brief Return true when `proc` and global VFS state permit the unchrooted parallel `Stat` fast path.
/// @param st Global POSIX server state.
/// @param proc Calling process entry.
/// @return True when neither `chroot` nor external mount providers are active.
/// @satisfies POSIX-2024-FD-002-01
static bool isUnchrootedFastStatEligible(const PosixServerState& st, const victorios::sys::ProcessEntry& proc) noexcept
{
    const size_t rootLen = boundedLength(proc.rootDir, victorios::sys::kMaxCwdLen);
    return (rootLen == 1U) && (proc.rootDir[0] == '/') && !st.vfsChrootEverUsed && st.vfsChrootIsRoot
        && !hasActivePosixMounts();
}

/// @brief Resolve an unchrooted VFS stat path under the shared reader lock.
/// @param workerId Logical worker index.
/// @param vfsBuf Worker-private VFS IPC buffer.
/// @param req Incoming IPC request message.
/// @param outClientBuf Output caller IPC buffer pointer.
/// @param outCopied Output byte length written into `vfsBuf->path`.
/// @return True when the request qualifies for parallel VFS `Stat`.
/// @satisfies POSIX-2024-FD-002-01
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
    if (!isUnchrootedFastStatEligible(st, *proc))
        return false;
    syncVfsCallerCreds(workerId, *vfsBuf, proc->creds);
    stampVfsCallerPid(vfsBuf, proc->pid);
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
/// @satisfies POSIX-2024-FD-002-01
static bool tryFastStatOp(uint32_t workerId, victorios::ipc::SharedIpcBuffer* vfsBuf, uint32_t vfsEp,
    const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep) noexcept
{
    victorios::ipc::SharedIpcBuffer* clientBuf = posixState().defaultClientBuf;
    size_t statCopied                          = 0U;
    if (!prepareFastStatPath(workerId, vfsBuf, req, clientBuf, statCopied))
        return false;
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Stat);
    vReq.regs[0] = static_cast<uint64_t>(statCopied);
    if (victorios::user::sysIpcCallFast(vfsEp, &vReq, &vRep) != 0LL) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return true;
    }
    if (static_cast<int64_t>(vRep.regs[0]) == 0LL) {
        PosixServerState& st = posixState();
        bool dummyM6         = false;
        victorios::sys::ScopedReadLock<victorios::user::ServerFutexPolicy> readGuard(st.procsLock);
        victorios::ipc::SharedIpcBuffer* recheckedBuf = nullptr;
        const victorios::sys::ProcessEntry* rechecked = resolveCallerProcess(req, recheckedBuf, dummyM6);
        if ((rechecked != nullptr) && (rechecked->state == victorios::sys::ProcessState::Running)
            && (recheckedBuf == clientBuf)) {
            copySpan(clientBuf->data, vfsBuf->data, sizeof(victorios::ipc::StatExtMeta));
        }
    }
    rep.regs[0] = vRep.regs[0];
    rep.regs[1] = vRep.regs[1];
    rep.regs[2] = vRep.regs[2];
    rep.regs[3] = vRep.regs[3];
    return true;
}

/// @brief Return true when `op` can change descriptor or process readiness for `poll()`.
/// @param op Dispatched POSIX operation opcode.
/// @return True when sleeping `poll()` waiters require wake-up after `op`.
/// @satisfies POSIX-2024-FD-002-01
static bool isPollStateChangingOp(victorios::ipc::PosixOp op) noexcept
{
    static constexpr victorios::ipc::PosixOp kWakeOps[] = {
        victorios::ipc::PosixOp::Write,
        victorios::ipc::PosixOp::Pwrite,
        victorios::ipc::PosixOp::Read,
        victorios::ipc::PosixOp::Pread,
        victorios::ipc::PosixOp::Close,
        victorios::ipc::PosixOp::Dup2,
        victorios::ipc::PosixOp::SockSend,
        victorios::ipc::PosixOp::SockRecv,
        victorios::ipc::PosixOp::SockSendMsg,
        victorios::ipc::PosixOp::SockRecvMsg,
        victorios::ipc::PosixOp::SockShutdown,
        victorios::ipc::PosixOp::Accept,
        victorios::ipc::PosixOp::Connect,
        victorios::ipc::PosixOp::PtyCtl,
        victorios::ipc::PosixOp::ExitProc,
        victorios::ipc::PosixOp::Kill,
        victorios::ipc::PosixOp::ReportReaped,
    };
    for (size_t i = 0U; i < (sizeof(kWakeOps) / sizeof(kWakeOps[0])); ++i) {
        if (op == kWakeOps[i])
            return true;
    }
    return false;
}

/// @brief Dispatch one validated POSIX request under the exclusive server lock.
/// @param op Incoming POSIX operation opcode.
/// @param ctx Active request context.
/// @satisfies POSIX-2024-FD-002-01
static void dispatchPosixOp(victorios::ipc::PosixOp op, RequestContext& ctx) noexcept
{
    if (dispatchFdOp(op, ctx) || dispatchFsOp(op, ctx) || dispatchProcOp(op, ctx) || dispatchPipePtyOp(op, ctx)
        || dispatchNetOp(op, ctx) || dispatchIpcOp(op, ctx) || dispatchProcFsMiscOp(op, ctx)
        || dispatchSvcBridgeOp(op, ctx)) {
        if (isPollStateChangingOp(op))
            notifyPollWaiters();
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
/// @satisfies POSIX-2024-FD-002-01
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

/// @brief Perform a locked read from an in-process anonymous pipe slot.
/// @param idx Local pipe slot index in `[0, kMaxPosixLocalPipes)`.
/// @param entry Validated descriptor entry from the caller process table.
/// @param clientBuf Caller shared IPC buffer receiving read bytes.
/// @param req Incoming IPC request message.
/// @param rep Outgoing IPC reply message.
/// @satisfies POSIX-2024-FD-002-01
static void readLocalPipeFast(size_t idx, const victorios::sys::FdEntry& entry,
    victorios::ipc::SharedIpcBuffer& clientBuf, const victorios::ipc::IpcMessage& req,
    victorios::ipc::IpcMessage& rep) noexcept
{
    const size_t bytes
        = req.regs[2] < victorios::ipc::kIpcDataMax ? static_cast<size_t>(req.regs[2]) : victorios::ipc::kIpcDataMax;
    const bool isM6Caller = (req.badge >= 0x100ULL) && (req.badge < 0x100ULL + kMaxPosixClientSlots);
    PosixServerState& st  = posixState();
    victorios::sys::ScopedSpinLock<victorios::user::ServerFutexPolicy> pipeGuard(st.localPipeLocks[idx]);
    int64_t readRc = st.localPipes[idx].read(victorios::types::Span<uint8_t>(clientBuf.data, bytes));
    if (isM6Caller && (readRc == 0LL) && (st.localPipes[idx].writerCount() > 0U)) {
        readRc      = victorios::abi::kErrAgain;
        rep.regs[1] = (entry.flags & victorios::fs::kOpenNonBlock) != 0U ? 1ULL : 0ULL;
    }
    rep.regs[0] = static_cast<uint64_t>(readRc);
}

/// @brief Execute a shared-read fast path for in-process anonymous pipe reads and writes under `S3` locking.
/// @param op Incoming POSIX operation (`Read` or `Write`).
/// @param entry Validated descriptor entry from the caller process table.
/// @param clientBuf Caller shared IPC buffer carrying payload bytes.
/// @param req Incoming IPC request message.
/// @param rep Outgoing IPC reply message.
/// @return True when handled directly on a local pipe.
/// @satisfies VICTORIOS-SRV-POSIX-001-01
static bool tryFastLocalPipeIo(victorios::ipc::PosixOp op, const victorios::sys::FdEntry& entry,
    victorios::ipc::SharedIpcBuffer& clientBuf, const victorios::ipc::IpcMessage& req,
    victorios::ipc::IpcMessage& rep) noexcept
{
    if (entry.backendId < kLocalPipeIdBase)
        return false;
    const size_t idx = static_cast<size_t>(entry.backendId - kLocalPipeIdBase);
    if (idx >= kMaxPosixLocalPipes)
        return false;
    if ((op == victorios::ipc::PosixOp::Read) && (entry.kind == victorios::sys::FdKind::PipeRead)) {
        readLocalPipeFast(idx, entry, clientBuf, req, rep);
        return true;
    }
    if ((op == victorios::ipc::PosixOp::Write) && (entry.kind == victorios::sys::FdKind::PipeWrite)) {
        const size_t bytes   = req.regs[2] < victorios::ipc::kIpcDataMax ? static_cast<size_t>(req.regs[2])
                                                                         : victorios::ipc::kIpcDataMax;
        PosixServerState& st = posixState();
        victorios::sys::ScopedSpinLock<victorios::user::ServerFutexPolicy> pipeGuard(st.localPipeLocks[idx]);
        rep.regs[0] = static_cast<uint64_t>(
            st.localPipes[idx].write(victorios::types::Span<const uint8_t>(clientBuf.data, bytes)));
        return true;
    }
    return false;
}

/// @brief Execute a shared-read fast path for in-process `AF_UNIX` socketpair reads and writes under `S3` locking.
/// @param op Incoming POSIX operation (`Read` or `Write`).
/// @param entry Validated descriptor entry from the caller process table.
/// @param clientBuf Caller shared IPC buffer carrying payload bytes.
/// @param req Incoming IPC request message.
/// @param rep Outgoing IPC reply message.
/// @return True when handled directly on a local socketpair.
/// @satisfies VICTORIOS-SRV-POSIX-001-01
static bool tryFastLocalUnixIo(victorios::ipc::PosixOp op, const victorios::sys::FdEntry& entry,
    victorios::ipc::SharedIpcBuffer& clientBuf, const victorios::ipc::IpcMessage& req,
    victorios::ipc::IpcMessage& rep) noexcept
{
    if (entry.kind != victorios::sys::FdKind::Socket)
        return false;
    if ((op == victorios::ipc::PosixOp::Read) && hasPendingUnixScmRights(entry.backendId))
        return false;
    size_t end          = 0U;
    LocalUnixPair* pair = getLocalUnixPair(entry.backendId, end);
    if (pair == nullptr)
        return false;
    const size_t slot = static_cast<size_t>(entry.backendId - kLocalUnixSockIdBase) >> 1U;
    const size_t bytes
        = req.regs[2] < victorios::ipc::kIpcDataMax ? static_cast<size_t>(req.regs[2]) : victorios::ipc::kIpcDataMax;
    victorios::sys::ScopedSpinLock<victorios::user::ServerFutexPolicy> sockGuard(posixState().localUnixLocks[slot]);
    const int64_t rc = (op == victorios::ipc::PosixOp::Read) ? localUnixRead(*pair, end, clientBuf.data, bytes, false)
                                                             : localUnixWrite(*pair, end, clientBuf.data, bytes);
    if ((rc == victorios::abi::kErrAgain) && ((entry.flags & victorios::fs::kOpenNonBlock) != 0U))
        rep.regs[1] = 1ULL;
    rep.regs[0] = static_cast<uint64_t>(rc);
    return true;
}

/// @brief Execute shared-read `S1` + per-object `S3` fast paths for local pipe and `AF_UNIX` stream I/O.
/// @param op Incoming POSIX operation opcode.
/// @param req Incoming IPC request message.
/// @param rep Outgoing IPC reply message.
/// @return True when the fast path handled the request.
/// @satisfies VICTORIOS-SRV-POSIX-001-01
static bool tryFastLocalStreamIo(
    victorios::ipc::PosixOp op, const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep) noexcept
{
    if ((op != victorios::ipc::PosixOp::Read) && (op != victorios::ipc::PosixOp::Write))
        return false;
    PosixServerState& st                       = posixState();
    victorios::ipc::SharedIpcBuffer* clientBuf = st.defaultClientBuf;
    bool isM6Caller                            = false;
    victorios::sys::ScopedReadLock<victorios::user::ServerFutexPolicy> readGuard(st.procsLock);
    victorios::sys::ProcessEntry* proc = resolveCallerProcess(req, clientBuf, isM6Caller);
    if ((proc == nullptr) || (proc->state != victorios::sys::ProcessState::Running) || (clientBuf == nullptr))
        return false;
    const victorios::sys::FdEntry* entry = proc->fds.getConst(static_cast<int32_t>(req.regs[1]));
    if (entry == nullptr)
        return false;
    return tryFastLocalPipeIo(op, *entry, *clientBuf, req, rep) || tryFastLocalUnixIo(op, *entry, *clientBuf, req, rep);
}

/// @brief Handle one incoming IPC message for worker `workerId`.
/// @param workerId Logical worker index.
/// @param req Incoming IPC request message.
/// @param rep Outgoing IPC reply message.
/// @satisfies VICTORIOS-SRV-POSIX-001-01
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
    if (tryFastLocalStreamIo(op, req, rep)) {
        if (static_cast<int64_t>(rep.regs[0]) > 0LL)
            notifyPollWaiters();
        return;
    }
    if ((op == victorios::ipc::PosixOp::Stat) && tryFastStatOp(workerId, vfsBuf, vfsEp, req, rep))
        return;

    victorios::sys::ScopedWriteLock<victorios::user::ServerFutexPolicy> writeGuard(st.procsLock);
    st.activeVfsEp      = vfsEp;
    st.activeNetEp      = kWorkerNetEpSlots[workerId];
    st.activeScratchCap = kPosixScratchCapSlot + workerId;

    victorios::ipc::SharedIpcBuffer* clientBuf = st.defaultClientBuf;
    if (isSvcBridgeOp(op)) {
        if (req.badge != victorios::ipc::kSvcCallerBadge) {
            rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
            return;
        }
        RequestContext svcCtx { req, rep, nullptr, clientBuf, vfsBuf, netBuf, workerId, false };
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - opcode already verified by isSvcBridgeOp
        (void)dispatchSvcBridgeOp(op, svcCtx);
        return;
    }
    bool isM6Caller                    = false;
    victorios::sys::ProcessEntry* proc = resolveCallerProcess(req, clientBuf, isM6Caller);
    if (!authorizeWorkerCaller(op, req, proc, isM6Caller)) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    if (proc != nullptr) {
        syncVfsCallerCreds(workerId, *vfsBuf, proc->creds);
        stampVfsCallerPid(vfsBuf, proc->pid);
        syncVfsChroot(vfsBuf, proc);
    }
    RequestContext ctx { req, rep, proc, clientBuf, vfsBuf, netBuf, workerId, isM6Caller };
    dispatchPosixOp(op, ctx);
}

/// @brief Execute the `posix.elf` request loop for logical worker `workerId`.
/// @param workerId Worker index in `[0..kMaxServerWorkers-1]`.
/// @satisfies VICTORIOS-SRV-POSIX-001-01
[[noreturn]] static void posixWorkerLoop(uint32_t workerId) noexcept
{
    const uint32_t scratchCap = kPosixScratchCapSlot + workerId;
    bool hasPendingReply      = false;
    victorios::ipc::IpcMessage pendingRep {};
    for (;;) {
        victorios::ipc::IpcMessage req {};
        if (hasPendingReply) {
            if (pendingRep.transferCapSlot == scratchCap) {
                if (victorios::user::sysIpcReply(&pendingRep) != 0LL)
                    victorios::user::sysExit(3LL);
                // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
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
        victorios::ipc::IpcMessage rep {};
        handleWorkerRequest(workerId, req, rep);
        pendingRep      = rep;
        hasPendingReply = true;
    }
}

/// @brief Entry trampoline for `posix.elf` worker thread `1`.
/// @satisfies VICTORIOS-SRV-POSIX-001-01
[[noreturn]] static void posixWorkerEntry1() noexcept
{
    posixWorkerLoop(1U);
}

/// @brief Entry trampoline for `posix.elf` worker thread `2`.
/// @satisfies VICTORIOS-SRV-POSIX-001-01
[[noreturn]] static void posixWorkerEntry2() noexcept
{
    posixWorkerLoop(2U);
}

/// @brief Entry trampoline for `posix.elf` worker thread `3`.
/// @satisfies VICTORIOS-SRV-POSIX-001-01
[[noreturn]] static void posixWorkerEntry3() noexcept
{
    posixWorkerLoop(3U);
}

/// @brief Map shared IPC buffers for workers and pooled clients during startup.
/// @satisfies VICTORIOS-SRV-POSIX-001-01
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
    initPosixSvcChannel();
}

/// @brief Spawn pinned worker threads on additional online CPUs.
/// @satisfies VICTORIOS-SRV-POSIX-001-01
static void spawnPosixWorkers() noexcept
{
    uint32_t onlineCpus = 1U;
    victorios::abi::VdsoSnapshot vdsoSnap {};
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
                // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
                (void)victorios::user::sysProcSpawnPinned(entries[w - 1U], stackTop, 0ULL, w);
            }
        }
    }
}

/// @brief Ring-3 entry point for the POSIX personality server (`posix.elf`).
/// @satisfies VICTORIOS-SRV-POSIX-001-45
extern "C" __attribute__((no_stack_protector)) [[noreturn]] void posixServerEntry()
{
    victorios::user::initServerStackGuard();
    mapServerIpcBuffers();

    PosixServerState& st = posixState();
    st.consoleTermios    = victorios::sys::PtyTermios::defaults();
    (void)st.procs.createInitProcess();
    st.sysv.reset();
    initPollWakeEpoch();
    {
        victorios::ipc::IpcMessage initReq {};
        victorios::ipc::IpcMessage initRep {};
        initReq.label = 0x1100ULL;
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
        (void)victorios::user::sysIpcCallFast(7U, &initReq, &initRep);
    }
    spawnPosixWorkers();
    posixWorkerLoop(0U);
}
