#include "PosixInternal.hpp"

/// @brief Track open descriptor references for `/dev/fb0` and restore text mode on final close.
/// @satisfies VICTORIOS-SRV-POSIX-001-58
void updateDevFbRef(bool increment) noexcept;
/// @brief Update open descriptor references on a `GpuFdSlot`.
/// @satisfies VICTORIOS-SRV-POSIX-001-58
void updateGpuFdRef(int32_t slotIdx, bool increment) noexcept;
/// @brief Update open descriptor references on a mount provider and unmount at zero refs.
/// @satisfies VICTORIOS-SRV-POSIX-001-58
void closeMountProvider(int32_t slotId, bool increment) noexcept;

/// @brief Return the singleton `PosixServerState` instance.
/// @satisfies VICTORIOS-SRV-POSIX-001-58
PosixServerState& posixState() noexcept
{
    static PosixServerState state {};
    return state;
}

/// @brief Return the local `AF_UNIX` socketpair and endpoint index matching `backendId`.
/// @satisfies VICTORIOS-SRV-POSIX-001-72
LocalUnixPair* getLocalUnixPair(int32_t backendId, size_t& outEnd) noexcept
{
    if (backendId < kLocalUnixSockIdBase)
        return nullptr;
    const size_t offset  = static_cast<size_t>(backendId - kLocalUnixSockIdBase);
    const size_t slot    = offset >> 1U;
    PosixServerState& st = posixState();
    if ((slot >= kMaxLocalUnixPairs) || !st.localUnixPairs[slot].active)
        return nullptr;
    outEnd = offset & 1U;
    return &st.localUnixPairs[slot];
}

/// @brief Read from one endpoint of a local `AF_UNIX` socketpair.
/// @satisfies VICTORIOS-SRV-POSIX-001-72
int64_t localUnixRead(LocalUnixPair& pair, size_t end, uint8_t* dst, size_t maxBytes, bool peek) noexcept
{
    const size_t peer = 1U - end;
    if (pair.shutRd[end])
        return 0LL;
    const victorios::types::Span<uint8_t> span(dst, maxBytes);
    const int64_t got = (end == 0U) ? (peek ? pair.bToA.peek(span) : pair.bToA.read(span))
                                    : (peek ? pair.aToB.peek(span) : pair.aToB.read(span));
    if ((got == 0LL) && (pair.refs[peer] > 0U) && !pair.shutWr[peer])
        return victorios::abi::kErrAgain;
    return got;
}

/// @brief Write to one endpoint of a local `AF_UNIX` socketpair.
/// @satisfies VICTORIOS-SRV-POSIX-001-72
int64_t localUnixWrite(LocalUnixPair& pair, size_t end, const uint8_t* src, size_t len) noexcept
{
    const size_t peer = 1U - end;
    if (pair.shutWr[end] || (pair.refs[peer] == 0U) || pair.shutRd[peer])
        return victorios::abi::kErrPipe;
    if (len == 0U)
        return 0LL;
    const victorios::types::Span<const uint8_t> span(src, len);
    const int64_t wrote = (end == 0U) ? pair.aToB.write(span) : pair.bToA.write(span);
    return (wrote == 0LL) ? victorios::abi::kErrAgain : wrote;
}

/// @brief Return the local anonymous pipe slot matching `backendId`, or `nullptr`.
/// @satisfies VICTORIOS-SRV-POSIX-001-58
victorios::fs::PipeBuffer* getLocalPipe(int32_t backendId) noexcept
{
    if (backendId < kLocalPipeIdBase)
        return nullptr;
    const size_t idx = static_cast<size_t>(backendId - kLocalPipeIdBase);
    return idx < kMaxPosixLocalPipes ? &posixState().localPipes[idx] : nullptr;
}

/// @brief Check whether a `StringView` path matches a static null-terminated literal.
/// @satisfies VICTORIOS-SRV-POSIX-001-58
bool isExactPath(victorios::types::StringView a, const char* b) noexcept
{
    size_t bLen = 0U;
    while (b[bLen] != '\0')
        ++bLen;
    if (a.size() != bLen)
        return false;
    for (size_t i = 0U; i < bLen; ++i) {
        if (a[i] != b[i])
            return false;
    }
    return true;
}

/// @brief Check whether the sender can signal the target process.
/// @satisfies VICTORIOS-SRV-POSIX-001-12
bool canSignal(const victorios::sys::ProcessCredentials& sender, const victorios::sys::ProcessEntry& target) noexcept
{
    return (sender.euid == victorios::sys::kRootUid) || (sender.euid == target.creds.uid)
        || (sender.euid == target.creds.suid) || (sender.uid == target.creds.uid) || (sender.uid == target.creds.suid);
}

/// @brief Check whether `senderProc` can send `sig` to `target`.
/// @satisfies VICTORIOS-SRV-POSIX-001-12
bool canSendSignal(
    const victorios::sys::ProcessEntry* senderProc, const victorios::sys::ProcessEntry& target, uint32_t sig) noexcept
{
    if (senderProc == nullptr)
        return true;
    if ((sig == victorios::sys::kSigCont) && (senderProc->sid != 0) && (senderProc->sid == target.sid))
        return true;
    return canSignal(senderProc->creds, target);
}

/// @brief Deliver a terminal job-control or window signal to the foreground group.
/// @satisfies VICTORIOS-SRV-POSIX-001-62
void deliverPtySignal(int32_t ptyId, int32_t fgPgid, uint32_t sig) noexcept
{
    PosixServerState& st = posixState();
    const int32_t ptySid = st.ptys.sessionId(ptyId);
    if ((ptySid <= 0) || (fgPgid <= 0) || (sig == 0U) || (sig > 31U))
        return;
    for (size_t idx = 0U; idx < victorios::sys::kMaxProcesses; ++idx) {
        victorios::sys::ProcessEntry* target = st.procs.entryAt(idx);
        if ((target == nullptr) || (target->state != victorios::sys::ProcessState::Running))
            continue;
        if ((target->pgid == fgPgid) && (target->sid == ptySid)) {
            if (target->kernelTid != 0ULL)
                // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort signal notification
                (void)victorios::user::sysKillTid(target->kernelTid, sig);
            (void)st.procs.sendSignal(target->pid, sig);
        }
    }
}

/// @brief Attach an attenuated shared memory capability to an IPC reply message.
/// @satisfies VICTORIOS-SRV-POSIX-001-73
bool attachReplySharedCap(victorios::ipc::IpcMessage& rep, uint32_t ownerCapSlot, bool writable) noexcept
{
    const uint32_t scratch = posixState().activeScratchCap;
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - cleanup path
    (void)victorios::user::sysCapRevoke(scratch);
    const uint32_t rwRights
        = writable ? (victorios::ipc::kRightRead | victorios::ipc::kRightWrite) : victorios::ipc::kRightRead;
    const uint32_t rights = rwRights | victorios::ipc::kRightGrant;
    if (victorios::user::sysCapMint(ownerCapSlot, scratch, rights, 1ULL) != 0LL)
        return false;
    rep.transferCapSlot = scratch;
    rep.recvCapSlot     = kClientSharedMapRecvSlot;
    return true;
}

/// @brief Find a cached file mapping for a process and VFS node.
/// @satisfies VICTORIOS-SRV-POSIX-001-73
int32_t findFileMmapCache(int32_t pid, int32_t nodeIdx) noexcept
{
    PosixServerState& st = posixState();
    for (size_t i = 0U; i < kMaxFileMmapCache; ++i) {
        if (st.fileMmapCache[i].used && (st.fileMmapCache[i].pid == pid) && (st.fileMmapCache[i].nodeIdx == nodeIdx))
            return static_cast<int32_t>(i);
    }
    return -1;
}

/// @brief Drop cached file mappings owned by a process or VFS node.
/// @satisfies VICTORIOS-SRV-POSIX-001-73
void dropFileMmapCache(int32_t pid, int32_t nodeIdx) noexcept
{
    PosixServerState& st = posixState();
    for (size_t i = 0U; i < kMaxFileMmapCache; ++i) {
        FileMmapCache& slot = st.fileMmapCache[i];
        if (!slot.used)
            continue;
        if (((pid < 0) || (slot.pid == pid)) && ((nodeIdx < 0) || (slot.nodeIdx == nodeIdx))) {
            if (slot.capSlot != victorios::ipc::kInvalidCapSlot)
                // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - cleanup path
                (void)victorios::user::sysCapRevoke(slot.capSlot);
            if (slot.virtBacking != 0ULL)
                // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
                (void)victorios::user::sysVmUnmap(slot.virtBacking, slot.allocBytes);
            slot = FileMmapCache {};
        }
    }
}

/// @brief Compare two bounded character arrays for byte equality.
/// @param lhs First character buffer.
/// @param rhs Second character buffer.
/// @param len Byte length to compare.
/// @return True when all `len` bytes match.
/// @satisfies VICTORIOS-SRV-POSIX-001-62
static bool bytesEqual(const char* lhs, const char* rhs, size_t len) noexcept
{
    for (size_t i = 0U; i < len; ++i) {
        if (lhs[i] != rhs[i])
            return false;
    }
    return true;
}

/// @brief Find a shared memory object slot by name.
/// @satisfies VICTORIOS-SRV-POSIX-001-73
int32_t findShmByName(const char* name, size_t len) noexcept
{
    PosixServerState& st = posixState();
    for (size_t i = 0U; i < kMaxShmObjects; ++i) {
        if (!st.shm[i].used || st.shm[i].unlinked)
            continue;
        const size_t cur = boundedLength(st.shm[i].name, kMaxShmNameLen);
        if ((cur == len) && bytesEqual(st.shm[i].name, name, len))
            return static_cast<int32_t>(i);
    }
    return -1;
}

/// @brief Release the backing frames of a shared memory object slot.
/// @satisfies VICTORIOS-SRV-POSIX-001-62
void freeShmBacking(size_t slot) noexcept
{
    ShmObject& obj = posixState().shm[slot];
    if (obj.capSlot != victorios::ipc::kInvalidCapSlot)
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - cleanup path
        (void)victorios::user::sysCapRevoke(obj.capSlot);
    if ((obj.virtBacking != 0ULL) && (obj.allocBytes != 0ULL))
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
        (void)victorios::user::sysVmUnmap(obj.virtBacking, obj.allocBytes);
    obj.virtBacking = 0ULL;
    obj.allocBytes  = 0ULL;
    obj.capSlot     = victorios::ipc::kInvalidCapSlot;
    obj.sizeBytes   = 0ULL;
}

/// @brief Zero extended stat metadata bytes inside `clientBuf->data`.
/// @satisfies VICTORIOS-SRV-POSIX-001-62
void clearStatExtMeta(victorios::ipc::SharedIpcBuffer* clientBuf) noexcept
{
    if (clientBuf == nullptr)
        return;
    for (size_t i = 0U; i < sizeof(victorios::ipc::StatExtMeta); ++i)
        clientBuf->data[i] = 0U;
}

/// @brief Compute length of a bounded null-terminated C string.
/// @satisfies VICTORIOS-SRV-POSIX-001-62
size_t boundedLength(const char* str, size_t cap) noexcept
{
    size_t len = 0U;
    while ((len < cap) && (str[len] != '\0'))
        ++len;
    return len;
}

/// @brief Resolve `/dev/console` node index from `vfs.elf` on first console write.
/// @satisfies VICTORIOS-SRV-POSIX-001-29
int32_t ensureConsoleNode(victorios::ipc::SharedIpcBuffer* vfsBuf) noexcept
{
    PosixServerState& st = posixState();
    if (st.consoleNode >= 0)
        return st.consoleNode;
    const size_t pathLen = victorios::ipc::copyPathToBuffer(*vfsBuf, "/dev/console");
    victorios::ipc::IpcMessage req {}, rep {};
    req.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Open);
    req.regs[0] = static_cast<uint64_t>(pathLen);
    req.regs[1] = 1ULL;
    if ((victorios::user::sysIpcCallFast(st.activeVfsEp, &req, &rep) != 0LL)
        || (static_cast<int64_t>(rep.regs[0]) != 0LL))
        return -1;
    st.consoleNode = static_cast<int32_t>(rep.regs[1]);
    return st.consoleNode;
}

/// @brief Return current Coordinated Universal Time (`UTC`) POSIX epoch seconds from kernel wall clock or ticks.
/// @satisfies VICTORIOS-SRV-POSIX-001-63
int64_t currentEpochSeconds() noexcept
{
    int64_t sec  = 0LL;
    int64_t nsec = 0LL;
    if ((victorios::user::sysGetWallClock(sec, nsec) == 0LL) && (sec >= 0LL))
        return sec;
    const int64_t ticks = victorios::user::sysGetTicks();
    return 1700000000LL + (ticks > 0LL ? (ticks / 100LL) : 0LL);
}

/// @brief Update pipe reference counts for a local or VFS-backed pipe descriptor.
/// @param entry Pipe file descriptor entry.
/// @param increment True to add one reference, or false to release one reference.
/// @satisfies VICTORIOS-SRV-POSIX-001-63
static void updatePipeBackendRef(const victorios::sys::FdEntry& entry, bool increment) noexcept
{
    const bool isWrite            = (entry.kind == victorios::sys::FdKind::PipeWrite);
    victorios::fs::PipeBuffer* lp = getLocalPipe(entry.backendId);
    if (lp != nullptr) {
        if (increment) {
            if (isWrite)
                lp->addWriter();
            else
                lp->addReader();
        } else if (isWrite) {
            lp->closeWriter();
        } else {
            lp->closeReader();
        }
        return;
    }
    victorios::ipc::IpcMessage vReq {}, vRep {};
    vReq.label   = static_cast<uint64_t>(increment ? victorios::ipc::VfsOp::PipeRef : victorios::ipc::VfsOp::PipeClose);
    vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry.backendId));
    vReq.regs[1] = isWrite ? 1ULL : 0ULL;
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
    (void)victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep);
}

/// @brief Update socket reference counts for a local socketpair or `net.elf` socket.
/// @param entry Socket file descriptor entry.
/// @param increment True to add one reference, or false to release one reference.
/// @satisfies VICTORIOS-SRV-POSIX-001-63
static void updateSocketBackendRef(const victorios::sys::FdEntry& entry, bool increment) noexcept
{
    size_t end          = 0U;
    LocalUnixPair* pair = getLocalUnixPair(entry.backendId, end);
    if (pair != nullptr) {
        if (increment) {
            ++pair->refs[end];
        } else if (pair->refs[end] > 0U) {
            --pair->refs[end];
            if (pair->refs[end] == 0U)
                drainUnixScmQueue(entry.backendId);
            if ((pair->refs[0] == 0U) && (pair->refs[1] == 0U))
                pair->reset();
        }
        // else: intentionally unhandled
        return;
    }
    victorios::ipc::IpcMessage nReq {}, nRep {};
    nReq.label   = static_cast<uint64_t>(increment ? victorios::ipc::NetOp::AddRef : victorios::ipc::NetOp::Close);
    nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry.backendId));
    if ((victorios::user::sysIpcCallFast(posixState().activeNetEp, &nReq, &nRep) == 0LL) && !increment
        && (nRep.regs[1] != 0ULL)) {
        drainUnixScmQueue(entry.backendId);
    }
}

/// @brief Update shared memory descriptor reference counts and reclaim unlinked slots.
/// @param entry Shared memory file descriptor entry.
/// @param increment True to add one reference, or false to release one reference.
/// @satisfies VICTORIOS-SRV-POSIX-001-63
static void updateShmBackendRef(const victorios::sys::FdEntry& entry, bool increment) noexcept
{
    const size_t slot    = static_cast<size_t>(entry.backendId);
    PosixServerState& st = posixState();
    if ((slot >= kMaxShmObjects) || !st.shm[slot].used)
        return;
    if (increment) {
        ++st.shm[slot].refs;
        return;
    }
    if (st.shm[slot].refs > 0U) {
        --st.shm[slot].refs;
        if ((st.shm[slot].refs == 0U) && st.shm[slot].unlinked) {
            freeShmBacking(slot);
            st.shm[slot] = ShmObject {};
        }
    }
}

/// @brief Update reference counts for a PTY master or slave descriptor.
/// @param entry PTY file descriptor entry.
/// @param increment True to add one reference, or false to close one reference.
/// @satisfies VICTORIOS-SRV-POSIX-001-63
static void updatePtyBackendRef(const victorios::sys::FdEntry& entry, bool increment) noexcept
{
    const bool isMaster = (entry.kind == victorios::sys::FdKind::PtyMaster);
    if (increment)
        posixState().ptys.addRef(entry.backendId, isMaster);
    else if (isMaster)
        posixState().ptys.closeMaster(entry.backendId);
    else
        posixState().ptys.closeSlave(entry.backendId);
}

/// @brief Forward reference updates for `VfsFile`, `Directory`, and `Rtc` descriptors.
/// @param entry Descriptor entry being duplicated or closed.
/// @param increment True on reference increment, false on close.
/// @return True when handled as a VFS node descriptor.
/// @satisfies VICTORIOS-SRV-POSIX-001-30
static bool tryUpdateVfsNodeRef(const victorios::sys::FdEntry& entry, bool increment) noexcept
{
    if ((entry.kind != victorios::sys::FdKind::VfsFile) && (entry.kind != victorios::sys::FdKind::Directory)
        && (entry.kind != victorios::sys::FdKind::Rtc)) {
        return false;
    }
    victorios::ipc::IpcMessage vReq {}, vRep {};
    vReq.label   = static_cast<uint64_t>(increment ? victorios::ipc::VfsOp::AddRef : victorios::ipc::VfsOp::Close);
    vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry.backendId));
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
    (void)victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep);
    return true;
}

/// @brief Forward close or duplicate reference updates to backend tables and servers.
/// @satisfies VICTORIOS-SRV-POSIX-001-30
void updateVfsPipeRef(const victorios::sys::FdEntry& entry, bool increment) noexcept
{
    if (tryUpdateVfsNodeRef(entry, increment))
        return;
    if ((entry.kind == victorios::sys::FdKind::PipeRead) || (entry.kind == victorios::sys::FdKind::PipeWrite))
        updatePipeBackendRef(entry, increment);
    else if (entry.kind == victorios::sys::FdKind::Socket)
        updateSocketBackendRef(entry, increment);
    else if ((entry.kind == victorios::sys::FdKind::PtyMaster) || (entry.kind == victorios::sys::FdKind::PtySlave))
        updatePtyBackendRef(entry, increment);
    else if (entry.kind == victorios::sys::FdKind::Shm)
        updateShmBackendRef(entry, increment);
    else if (entry.kind == victorios::sys::FdKind::Framebuffer)
        updateDevFbRef(increment);
    else if (entry.kind == victorios::sys::FdKind::GpuDevice)
        updateGpuFdRef(entry.backendId, increment);
    else if (entry.kind == victorios::sys::FdKind::MountProvider)
        closeMountProvider(entry.backendId, increment);
    else { /* No reference callback needed. */
    }
}

/// @brief Map a resolved real-namespace path into the caller's `chroot` root when active.
/// @satisfies VICTORIOS-SRV-POSIX-001-30
bool applyChrootRoot(const victorios::sys::ProcessEntry* proc, victorios::types::StringView inPath, char* outBuf,
    size_t outCap, size_t& outLen) noexcept
{
    const char* rootRaw  = proc != nullptr ? proc->rootDir : "/";
    const size_t rootLen = boundedLength(rootRaw, victorios::sys::kMaxCwdLen);
    const size_t inLen   = inPath.size();
    const bool jailed    = rootLen > 1U;
    bool inside          = jailed && (inLen >= rootLen) && bytesEqual(inPath.data(), rootRaw, rootLen);
    if (inside && (inLen > rootLen) && (inPath[rootLen] != '/'))
        inside = false;
    if (!jailed || inside) {
        if (inLen + 1U > outCap)
            return false;
        copySpan(asBytePtr(outBuf), asConstBytePtr(inPath.data()), inLen);
        outBuf[inLen] = '\0';
        outLen        = inLen;
        return true;
    }
    if (rootLen + inLen + 1U > outCap)
        return false;
    copySpan(asBytePtr(outBuf), asConstBytePtr(rootRaw), rootLen);
    copySpan(asBytePtr(outBuf + rootLen), asConstBytePtr(inPath.data()), inLen);
    outBuf[rootLen + inLen] = '\0';
    outLen                  = rootLen + inLen;
    return true;
}

/// @brief Resolve a pair of client paths into `vfsBuf->path` and `vfsBuf->data`.
/// @satisfies VICTORIOS-SRV-POSIX-001-30
bool resolveDualPathsToVfs(
    const RequestContext& ctx, size_t len1, size_t len2, size_t& outLen1, size_t& outLen2) noexcept
{
    const char* cwdRaw = ctx.proc != nullptr ? ctx.proc->cwd : "/";
    const victorios::types::StringView cwd(cwdRaw, boundedLength(cwdRaw, victorios::sys::kMaxCwdLen));
    const victorios::types::StringView p1 = victorios::ipc::readPathFromBuffer(*ctx.clientBuf, len1);

    const size_t limit2 = len2 < (victorios::ipc::kIpcPathMax - 1U) ? len2 : (victorios::ipc::kIpcPathMax - 1U);
    const char* dataStr = asConstCharPtr(ctx.clientBuf->data);
    const victorios::types::StringView p2(dataStr, boundedLength(dataStr, limit2));
    char resolved1[victorios::fs::kMaxVfsPathLen] {};
    size_t resolvedLen1 = 0U;
    if (!victorios::fs::VfsCore::resolvePath(cwd, p1, resolved1, sizeof(resolved1), resolvedLen1))
        return false;
    if (!applyChrootRoot(ctx.proc, victorios::types::StringView(resolved1, resolvedLen1), ctx.vfsBuf->path,
            victorios::ipc::kIpcPathMax, outLen1))
        return false;
    char resolved2[victorios::fs::kMaxVfsPathLen] {};
    size_t resolvedLen2 = 0U;
    if (!victorios::fs::VfsCore::resolvePath(cwd, p2, resolved2, sizeof(resolved2), resolvedLen2))
        return false;
    return applyChrootRoot(ctx.proc, victorios::types::StringView(resolved2, resolvedLen2), asCharPtr(ctx.vfsBuf->data),
        victorios::ipc::kIpcPathMax, outLen2);
}

/// @brief Adjust backend reference counts for every descriptor inside `table`.
/// @satisfies VICTORIOS-SRV-POSIX-001-30
void updateTablePipeRefs(victorios::sys::FdTable& table, bool increment) noexcept
{
    for (int32_t fd = 0; fd < static_cast<int32_t>(victorios::sys::kMaxFds); ++fd) {
        const victorios::sys::FdEntry* entry = table.getConst(fd);
        if (entry != nullptr) {
            updateVfsPipeRef(*entry, increment);
            if (!increment)
                (void)table.close(fd);
        }
    }
}

/// @brief Release close-on-exec descriptors in `table` while notifying backends.
/// @satisfies VICTORIOS-SRV-POSIX-001-64
void closeCloexecWithNotify(victorios::sys::FdTable& table) noexcept
{
    for (int32_t fd = 0; fd < static_cast<int32_t>(victorios::sys::kMaxFds); ++fd) {
        const victorios::sys::FdEntry* entry = table.getConst(fd);
        if ((entry != nullptr) && entry->cloexec) {
            const victorios::sys::FdEntry copy = *entry;
            (void)table.close(fd);
            updateVfsPipeRef(copy, false);
        }
    }
}

/// @brief Check whether cached VFS caller credentials match `creds`.
/// @param cached Cached credential record for a worker.
/// @param creds Active caller credentials.
/// @param ng Bounded supplementary group count.
/// @return True when all credential fields and groups match.
/// @satisfies VICTORIOS-SRV-POSIX-001-64
static bool credsMatchCache(
    const victorios::ipc::VfsCallerCreds& cached, const victorios::sys::ProcessCredentials& creds, uint32_t ng) noexcept
{
    if ((cached.uid != creds.uid) || (cached.euid != creds.euid) || (cached.gid != creds.gid)
        || (cached.egid != creds.egid) || (cached.ngroups != ng))
        return false;
    for (uint32_t i = 0U; i < ng; ++i) {
        if (cached.groups[i] != creds.groups[i])
            return false;
    }
    return true;
}

/// @brief Write caller credentials into `vfsBuf` when they differ from the worker cache.
/// @satisfies VICTORIOS-SRV-POSIX-001-74
void syncVfsCallerCreds(uint32_t workerId, victorios::ipc::SharedIpcBuffer& vfsBuf,
    const victorios::sys::ProcessCredentials& creds) noexcept
{
    if (workerId >= victorios::ipc::kMaxServerWorkers) {
        victorios::sys::writeCallerCreds(vfsBuf, creds);
        return;
    }
    PosixServerState& st = posixState();
    const uint32_t ng    = creds.ngroups < victorios::sys::kMaxGroups ? creds.ngroups : victorios::sys::kMaxGroups;

    victorios::ipc::VfsCallerCreds& cached = st.lastVfsCreds[workerId];
    if (st.hasLastVfsCreds[workerId] && credsMatchCache(cached, creds, ng))
        return;
    victorios::sys::writeCallerCreds(vfsBuf, creds);
    cached.uid     = creds.uid;
    cached.euid    = creds.euid;
    cached.gid     = creds.gid;
    cached.egid    = creds.egid;
    cached.ngroups = ng;
    for (uint32_t i = 0U; i < ng; ++i)
        cached.groups[i] = creds.groups[i];
    st.hasLastVfsCreds[workerId] = true;
}

/// @brief Return the effective chroot root string for `proc`.
/// @param proc Active calling process entry, or `nullptr`.
/// @return Non-empty root path string, defaulting to `"/"`.
/// @satisfies VICTORIOS-SRV-POSIX-001-64
static const char* effectiveChrootPath(const victorios::sys::ProcessEntry* proc) noexcept
{
    return ((proc != nullptr) && (proc->rootDir[0] != '\0')) ? proc->rootDir : "/";
}

/// @brief Synchronise `vfs.elf` symlink confinement root with `proc->rootDir`.
/// @satisfies VICTORIOS-SRV-POSIX-001-74
void syncVfsChroot(victorios::ipc::SharedIpcBuffer* vfsBuf, const victorios::sys::ProcessEntry* proc) noexcept
{
    if (vfsBuf == nullptr)
        return;
    PosixServerState& st = posixState();
    const char* want     = effectiveChrootPath(proc);
    const size_t wantLen = boundedLength(want, victorios::sys::kMaxCwdLen);
    if (st.vfsChrootIsRoot && (wantLen == 1U) && (want[0] == '/'))
        return;
    const size_t curLen = boundedLength(st.activeVfsChroot, sizeof(st.activeVfsChroot));
    if ((wantLen == curLen) && bytesEqual(want, st.activeVfsChroot, wantLen))
        return;
    const size_t copied = victorios::ipc::copyPathToBuffer(*vfsBuf, victorios::types::StringView(want, wantLen));
    victorios::ipc::IpcMessage req {}, rep {};
    req.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::SetChroot);
    req.regs[0] = static_cast<uint64_t>(copied);
    if (victorios::user::sysIpcCallFast(st.activeVfsEp, &req, &rep) == 0LL) {
        copySpan(asBytePtr(st.activeVfsChroot), asConstBytePtr(want), wantLen);
        st.activeVfsChroot[wantLen] = '\0';
        st.vfsChrootIsRoot          = ((wantLen == 1U) && (want[0] == '/'));
    }
}

/// @brief Check whether a real-namespace path lies strictly inside `proc->rootDir`.
/// @satisfies VICTORIOS-SRV-POSIX-001-64
bool isPathInsideRootDir(const victorios::sys::ProcessEntry* proc, const char* path, size_t pathLen) noexcept
{
    if (proc == nullptr)
        return true;
    const size_t rootLen = boundedLength(proc->rootDir, victorios::sys::kMaxCwdLen);
    return victorios::sys::isPathWithinRoot(
        victorios::types::StringView(path, pathLen), victorios::types::StringView(proc->rootDir, rootLen));
}

/// @brief Copy a `NetEndpointAddr` into an IPC path buffer and zero trailing bytes.
/// @satisfies VICTORIOS-SRV-POSIX-001-64
void copyNetEndpointToBuf(char (&dst)[victorios::ipc::kIpcPathMax], const void* src) noexcept
{
    constexpr size_t kAddrBytes = sizeof(victorios::net::NetEndpointAddr);
    copySpan(asBytePtr(dst), static_cast<const uint8_t*>(src), kAddrBytes);
    for (size_t i = kAddrBytes; i < victorios::ipc::kIpcPathMax; ++i)
        dst[i] = '\0';
}

/// @brief Copy a `NetEndpointAddr` from `clientBuf` to `netBuf`, confining `AF_UNIX` paths.
/// @satisfies VICTORIOS-SRV-POSIX-001-31
bool copyConfinedSocketAddr(const victorios::sys::ProcessEntry* proc, const victorios::ipc::SharedIpcBuffer* clientBuf,
    victorios::ipc::SharedIpcBuffer* netBuf) noexcept
{
    victorios::net::NetEndpointAddr addr {};
    copyToObject(addr, clientBuf->path);
    if (addr.family == victorios::net::kAfUnix) {
        const size_t maxLen = victorios::net::kUnixPathMax - 1U;
        const size_t len    = addr.pathLen < maxLen ? static_cast<size_t>(addr.pathLen) : maxLen;
        const size_t actual = boundedLength(addr.unixPath, len);
        const char* cwdRaw  = proc != nullptr ? proc->cwd : "/";
        const victorios::types::StringView cwd(cwdRaw, boundedLength(cwdRaw, victorios::sys::kMaxCwdLen));
        char resolved[victorios::fs::kMaxVfsPathLen] {};
        size_t resolvedLen = 0U;
        if (!victorios::fs::VfsCore::resolvePath(
                cwd, victorios::types::StringView(addr.unixPath, actual), resolved, sizeof(resolved), resolvedLen))
            return false;
        char jailed[victorios::net::kUnixPathMax] {};
        size_t jailedLen = 0U;
        if (!applyChrootRoot(
                proc, victorios::types::StringView(resolved, resolvedLen), jailed, sizeof(jailed), jailedLen))
            return false;
        for (size_t i = 0U; i < sizeof(addr.unixPath); ++i)
            addr.unixPath[i] = i < jailedLen ? jailed[i] : '\0';
        addr.pathLen = static_cast<uint32_t>(jailedLen);
    }
    copyNetEndpointToBuf(netBuf->path, &addr);
    return true;
}

/// @brief Compute parent directory prefix length for an absolute `AF_UNIX` path.
/// @param path Absolute socket path.
/// @param pathLen Bounded byte length of `path`.
/// @return Parent directory byte length, or `0` when invalid.
/// @satisfies VICTORIOS-SRV-POSIX-001-31
static size_t unixParentDirLength(const char* path, size_t pathLen) noexcept
{
    if ((pathLen <= 1U) || (path[0] != '/'))
        return 0U;
    size_t lastSlash = pathLen - 1U;
    while ((lastSlash > 0U) && (path[lastSlash] != '/'))
        --lastSlash;
    return (lastSlash == 0U) ? 1U : lastSlash;
}

/// @brief Check VFS parent directory DAC permissions for an `AF_UNIX` socket address.
/// @satisfies VICTORIOS-SRV-POSIX-001-31
int64_t checkAfUnixParentAccess(const victorios::sys::ProcessEntry* proc, victorios::ipc::SharedIpcBuffer* vfsBuf,
    const victorios::net::NetEndpointAddr& addr, bool requireWrite) noexcept
{
    if ((proc == nullptr) || (vfsBuf == nullptr) || (addr.family != victorios::net::kAfUnix))
        return 0LL;
    const size_t maxLen    = victorios::net::kUnixPathMax - 1U;
    const size_t pathLen   = addr.pathLen < victorios::net::kUnixPathMax ? static_cast<size_t>(addr.pathLen) : maxLen;
    const size_t parentLen = unixParentDirLength(addr.unixPath, pathLen);
    if (parentLen == 0U)
        return victorios::abi::kErrInvalidArg;
    const size_t copied
        = victorios::ipc::copyPathToBuffer(*vfsBuf, victorios::types::StringView(addr.unixPath, parentLen));
    victorios::ipc::IpcMessage sReq {}, sRep {};
    sReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Stat);
    sReq.regs[0] = static_cast<uint64_t>(copied);
    if (victorios::user::sysIpcCallFast(posixState().activeVfsEp, &sReq, &sRep) != 0LL)
        return victorios::abi::kErrIo;
    const int64_t rc = static_cast<int64_t>(sRep.regs[0]);
    if (rc != 0LL)
        return rc;
    if (static_cast<victorios::fs::NodeKind>(sRep.regs[1] & 0xFFULL) != victorios::fs::NodeKind::Directory)
        return victorios::abi::kErrNotDir;
    const uint32_t mode = static_cast<uint32_t>((sRep.regs[1] >> 16U) & 0xFFFULL);
    victorios::ipc::StatExtMeta meta {};
    copyToObject(meta, vfsBuf->data);
    const uint32_t need
        = requireWrite ? (victorios::sys::kAccessWrite | victorios::sys::kAccessExec) : victorios::sys::kAccessExec;
    return victorios::sys::checkFileAccess(proc->creds, mode, meta.uid, meta.gid, need)
        ? 0LL
        : victorios::abi::kErrPermission;
}

/// @brief Check whether `proc` holds a live generation-matched reference to queue `id`.
/// @satisfies VICTORIOS-SRV-POSIX-001-65
bool hasValidMqRef(const victorios::sys::ProcessEntry& proc, int32_t id) noexcept
{
    if ((id < 0) || (static_cast<size_t>(id) >= victorios::sys::kProcessMaxMqs))
        return false;
    PosixServerState& st = posixState();
    const size_t idx     = static_cast<size_t>(id);
    return (proc.mqOpenRefs[idx] > 0U) && st.posixMqs.isActive(id)
        && (proc.mqOpenGen[idx] == st.posixMqs.mqGeneration(id));
}

/// @brief Check whether `proc` holds a live generation-matched reference to semaphore `id`.
/// @satisfies VICTORIOS-SRV-POSIX-001-65
bool hasValidSemRef(const victorios::sys::ProcessEntry& proc, int32_t id) noexcept
{
    if ((id < 0) || (static_cast<size_t>(id) >= victorios::sys::kProcessMaxSems))
        return false;
    PosixServerState& st = posixState();
    const size_t idx     = static_cast<size_t>(id);
    return (proc.semOpenRefs[idx] > 0U) && st.posixSems.isActive(id)
        && (proc.semOpenGen[idx] == st.posixSems.semGeneration(id));
}

/// @brief Release all POSIX message queue and semaphore handles owned by `proc`.
/// @satisfies VICTORIOS-SRV-POSIX-001-65
void releaseProcIpcHandles(victorios::sys::ProcessEntry& proc) noexcept
{
    PosixServerState& st = posixState();
    for (size_t i = 0U; i < victorios::sys::kProcessMaxMqs; ++i) {
        const int32_t id = static_cast<int32_t>(i);
        const bool match = st.posixMqs.isActive(id) && (proc.mqOpenGen[i] == st.posixMqs.mqGeneration(id));
        while (proc.mqOpenRefs[i] > 0U) {
            --proc.mqOpenRefs[i];
            if (match)
                (void)st.posixMqs.mqClose(id);
        }
        proc.mqOpenGen[i]    = 0ULL;
        proc.mqAccessMask[i] = 0U;
    }
    for (size_t i = 0U; i < victorios::sys::kProcessMaxSems; ++i) {
        const int32_t id = static_cast<int32_t>(i);
        const bool match = st.posixSems.isActive(id) && (proc.semOpenGen[i] == st.posixSems.semGeneration(id));
        while (proc.semOpenRefs[i] > 0U) {
            --proc.semOpenRefs[i];
            if (!match)
                continue;
            const uint64_t oldBack = st.posixSems.semBacking(id);
            if ((st.posixSems.semClose(id) == 0LL) && (oldBack != 0ULL) && (st.posixSems.semBacking(id) == 0ULL)) {
                // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
                (void)victorios::user::sysCapRevoke(kPosixSemCapSlotBase + static_cast<uint32_t>(i));
                // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - cleanup path
                (void)victorios::user::sysVmUnmap(oldBack, 4096ULL);
            }
        }
        proc.semOpenGen[i] = 0ULL;
    }
}

/// @brief Tear down all descriptors, IPC handles, locks, and mmap caches for `target`.
/// @satisfies VICTORIOS-SRV-POSIX-001-65
void teardownProcessResources(victorios::sys::ProcessEntry& target, bool releaseBackendRefs) noexcept
{
    if (releaseBackendRefs) {
        updateTablePipeRefs(target.fds, false);
        releaseProcIpcHandles(target);
    }
    posixState().fileLocks.releaseProcess(target.pid);
    dropFileMmapCache(target.pid, -1);
}

/// @brief Generate a non-zero 64-bit entropy token authenticating a forked child bind.
/// @satisfies VICTORIOS-SRV-POSIX-001-32
uint64_t nextForkBindToken() noexcept
{
    uint64_t tok = 0ULL;
    if (victorios::user::sysGetEntropy(&tok, sizeof(tok)) != 0LL)
        return 0ULL;
    return tok | 1ULL;
}

/// @brief Resolve active `ProcessEntry` and client IPC buffer from sender badge.
/// @satisfies VICTORIOS-SRV-POSIX-001-32
victorios::sys::ProcessEntry* resolveCallerProcess(
    const victorios::ipc::IpcMessage& req, victorios::ipc::SharedIpcBuffer*& outBuf, bool& outIsM6) noexcept
{
    PosixServerState& st = posixState();
    if ((req.badge >= 0x100ULL) && (req.badge < 0x100ULL + kMaxPosixClientSlots)) {
        const uint32_t slot = static_cast<uint32_t>(req.badge - 0x100ULL);
        outBuf              = st.clientPoolBufs[slot] != nullptr ? st.clientPoolBufs[slot] : st.defaultClientBuf;
        outIsM6             = true;
        return st.procs.findByClientSlot(slot);
    }
    outBuf  = st.defaultClientBuf;
    outIsM6 = false;
    return st.procs.findProcess(static_cast<int32_t>(req.regs[0]));
}

/// @brief Resolve client path relative to `proc` working directory into `vfsBuf->path`.
/// @satisfies VICTORIOS-SRV-POSIX-001-32
size_t resolveClientPathToVfs(const victorios::sys::ProcessEntry* proc,
    const victorios::ipc::SharedIpcBuffer* clientBuf, size_t rawLen, victorios::ipc::SharedIpcBuffer* vfsBuf) noexcept
{
    const victorios::types::StringView raw = victorios::ipc::readPathFromBuffer(*clientBuf, rawLen);
    const char* cwdRaw                     = proc != nullptr ? proc->cwd : "/";
    const victorios::types::StringView cwd(cwdRaw, boundedLength(cwdRaw, victorios::sys::kMaxCwdLen));
    char resolved[victorios::fs::kMaxVfsPathLen] {};
    size_t resolvedLen = 0U;
    if (!victorios::fs::VfsCore::resolvePath(cwd, raw, resolved, sizeof(resolved), resolvedLen))
        return 0U;
    size_t outLen = 0U;
    if (!applyChrootRoot(proc, victorios::types::StringView(resolved, resolvedLen), vfsBuf->path,
            victorios::ipc::kIpcPathMax, outLen))
        return 0U;
    return outLen;
}
