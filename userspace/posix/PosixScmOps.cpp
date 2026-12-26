#include "PosixInternal.hpp"

/// @brief Return true when at least one queued `SCM_RIGHTS` bundle awaits `backendId`.
/// @satisfies VICTORIOS-CORE-002-08
bool hasPendingUnixScmRights(int32_t backendId) noexcept
{
    return posixState().scmQueue.hasPendingForTarget(backendId);
}

/// @brief Release backend references held by all entries in `bundle`.
/// @param bundle Descriptor bundle whose backend references are released.
/// @param startIdx First entry index inside `bundle.entries` to release.
/// @satisfies VICTORIOS-CORE-002-05
static void releaseBundleRefs(const victorios::net::ScmRightsBundle& bundle, size_t startIdx) noexcept
{
    for (size_t i = startIdx; i < bundle.fdCount; ++i)
        updateVfsPipeRef(bundle.entries[i], false);
}

/// @brief Pop and release every queued `SCM_RIGHTS` bundle targeting `backendId`.
/// @satisfies VICTORIOS-CORE-002-05
void drainUnixScmQueue(int32_t backendId) noexcept
{
    PosixServerState& st = posixState();
    victorios::net::ScmRightsBundle bundle {};
    for (size_t i = 0U; i < victorios::net::kMaxScmQueueDepth; ++i) {
        if (!st.scmQueue.popOldestForTarget(backendId, bundle))
            break;
        releaseBundleRefs(bundle, 0U);
    }
}

/// @brief Query whether `backendId` refers to an `AF_UNIX` socket descriptor.
/// @param backendId Socket backend identifier inside `posix.elf` or `net.elf`.
/// @return True when backed by `LocalUnixPair` or a `net.elf` `AF_UNIX` socket.
/// @satisfies VICTORIOS-CORE-002-05
static bool isAfUnixBackend(int32_t backendId) noexcept
{
    size_t end = 0U;
    if (getLocalUnixPair(backendId, end) != nullptr)
        return true;
    victorios::ipc::IpcMessage nReq {};
    victorios::ipc::IpcMessage nRep {};
    nReq.label   = static_cast<uint64_t>(victorios::ipc::NetOp::GetSockOpt);
    nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(backendId));
    nReq.regs[1] = static_cast<uint64_t>(victorios::net::kSolSocket);
    nReq.regs[2] = static_cast<uint64_t>(victorios::net::kSoDomain);
    if (victorios::user::sysIpcCallFast(posixState().activeNetEp, &nReq, &nRep) != 0LL)
        return false;
    return (static_cast<int64_t>(nRep.regs[0]) == 0LL)
        && (static_cast<int32_t>(static_cast<int64_t>(nRep.regs[1])) == victorios::net::kAfUnix);
}

/// @brief Validate and snapshot sender descriptor entries for an `SCM_RIGHTS` transfer.
/// @param ctx Active request context.
/// @param ctrlLen Byte length of control buffer at `clientBuf->data[0..ctrlLen)`.
/// @param outEntries Output descriptor entries prepared for queueing.
/// @param outCount Output count of descriptors to duplicate and queue.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-CORE-002-05
static int64_t prepareScmEntries(RequestContext& ctx, size_t ctrlLen,
    victorios::sys::FdEntry (&outEntries)[victorios::net::kMaxScmRightsFds], size_t& outCount) noexcept
{
    int32_t rawFds[victorios::net::kMaxScmRightsFds] {};
    const int64_t parseRc = victorios::net::validateScmCmsg(ctx.clientBuf->data, ctrlLen, rawFds, outCount);
    if (parseRc != 0LL)
        return parseRc;
    for (size_t i = 0U; i < outCount; ++i) {
        const victorios::sys::FdEntry* src = ctx.proc->fds.getConst(rawFds[i]);
        if (src == nullptr)
            return victorios::abi::kErrBadCap;
        const bool isUnix = (src->kind == victorios::sys::FdKind::Socket) && isAfUnixBackend(src->backendId);
        if (!victorios::net::isTransferableScmEntry(*src, isUnix))
            return victorios::abi::kErrInvalidArg;
        outEntries[i]         = *src;
        outEntries[i].cloexec = false;
        outEntries[i].clofork = false;
    }
    return 0LL;
}

/// @brief Transmit payload for `SockSendMsg` and resolve the receiving `AF_UNIX` backend ID.
/// @param ctx Active request context.
/// @param entry Sending socket descriptor entry.
/// @param payloadLen Payload byte length following the wire control prefix.
/// @param outTargetId Output receiving `AF_UNIX` backend ID, or `-1`.
/// @return Bytes transmitted, or negative kernel errno.
/// @satisfies VICTORIOS-CORE-002-08
static int64_t sendScmPayload(
    RequestContext& ctx, const victorios::sys::FdEntry& entry, size_t payloadLen, int32_t& outTargetId) noexcept
{
    outTargetId          = -1;
    const uint8_t* src   = ctx.clientBuf->data + victorios::net::kMaxScmWireControlBytes;
    size_t end           = 0U;
    LocalUnixPair* pair  = getLocalUnixPair(entry.backendId, end);
    const bool hasDstAdr = (ctx.req.regs[3] & 1ULL) != 0ULL;
    if (pair != nullptr) {
        outTargetId = static_cast<int32_t>(static_cast<uint32_t>(entry.backendId) ^ 1U);
        if (payloadLen == 0U)
            return (pair->shutWr[end] || (pair->refs[end ^ 1U] == 0U)) ? victorios::abi::kErrPipe : 0LL;
        return localUnixWrite(*pair, end, src, payloadLen);
    }
    if (hasDstAdr) {
        if (!copyConfinedSocketAddr(ctx.proc, ctx.clientBuf, ctx.netBuf))
            return victorios::abi::kErrInvalidArg;
        victorios::net::NetEndpointAddr dstAddr {};
        copyToObject(dstAddr, ctx.netBuf->path);
        const int64_t uRc = checkAfUnixParentAccess(ctx.proc, ctx.vfsBuf, dstAddr, false);
        if (uRc != 0LL)
            return uRc;
    }
    copySpan(ctx.netBuf->data, src, payloadLen);
    victorios::ipc::IpcMessage nReq {};
    victorios::ipc::IpcMessage nRep {};
    nReq.label   = static_cast<uint64_t>(victorios::ipc::NetOp::SendTo);
    nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry.backendId));
    nReq.regs[1] = static_cast<uint64_t>(payloadLen);
    nReq.regs[2] = hasDstAdr ? 1ULL : 0ULL;
    if (victorios::user::sysIpcCallFast(posixState().activeNetEp, &nReq, &nRep) != 0LL)
        return victorios::abi::kErrInvalidArg;
    outTargetId = static_cast<int32_t>(static_cast<int64_t>(nRep.regs[1]));
    return static_cast<int64_t>(nRep.regs[0]);
}

/// @brief Validate `AF_UNIX` domain, ancillary headers, and queue room before sending.
/// @param ctx Active request context.
/// @param entry Sending socket descriptor entry.
/// @param ctrlLen Control payload length in bytes.
/// @param dupEntries Output array receiving duplicated descriptor entries.
/// @param fdCount Output count of entries prepared in `dupEntries`.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-CORE-002-08
static int64_t validateScmSendRequest(RequestContext& ctx, const victorios::sys::FdEntry& entry, size_t ctrlLen,
    victorios::sys::FdEntry (&dupEntries)[victorios::net::kMaxScmRightsFds], size_t& fdCount) noexcept
{
    fdCount = 0U;
    if (ctrlLen == 0U)
        return 0LL;
    if (!isAfUnixBackend(entry.backendId))
        return victorios::abi::kErrOpNotSupp;
    const int64_t prepRc = prepareScmEntries(ctx, ctrlLen, dupEntries, fdCount);
    if (prepRc != 0LL)
        return prepRc;
    if ((fdCount > 0U) && (posixState().scmQueue.activeCount() >= victorios::net::kMaxScmQueueDepth))
        return victorios::abi::kErrNoMem;
    return 0LL;
}

/// @brief Retain backend references and enqueue an `SCM_RIGHTS` bundle after payload send.
/// @param targetId Receiving `AF_UNIX` backend socket identifier.
/// @param dupEntries Array of prepared descriptor entries.
/// @param fdCount Number of entries in `dupEntries`.
/// @return Zero on success, or `kErrNoMem` after releasing retained references.
/// @satisfies VICTORIOS-CORE-002-08
static int64_t enqueueScmAfterSend(int32_t targetId, const victorios::sys::FdEntry* dupEntries, size_t fdCount) noexcept
{
    if ((fdCount == 0U) || (targetId < 0))
        return 0LL;
    for (size_t i = 0U; i < fdCount; ++i)
        updateVfsPipeRef(dupEntries[i], true);
    if (posixState().scmQueue.enqueue(targetId, dupEntries, fdCount))
        return 0LL;
    for (size_t i = 0U; i < fdCount; ++i)
        updateVfsPipeRef(dupEntries[i], false);
    return victorios::abi::kErrNoMem;
}

/// @brief Handle `PosixOp::SockSendMsg` with optional `AF_UNIX` `SCM_RIGHTS` control payload.
/// @satisfies VICTORIOS-CORE-002-05
void handleSockSendMsg(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.getConst(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if ((entry == nullptr) || (entry->kind != victorios::sys::FdKind::Socket)) {
        ctx.rep.regs[0]
            = static_cast<uint64_t>(entry == nullptr ? victorios::abi::kErrBadCap : victorios::abi::kErrNotSock);
        return;
    }
    const size_t payloadLen = static_cast<size_t>(ctx.req.regs[2] & 0xFFFFFFFFULL);
    const size_t ctrlLen    = static_cast<size_t>(ctx.req.regs[2] >> 32U);
    if ((payloadLen > victorios::net::kMaxScmWirePayloadBytes) || (ctrlLen > victorios::net::kMaxScmWireControlBytes)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    victorios::sys::FdEntry dupEntries[victorios::net::kMaxScmRightsFds] {};
    size_t fdCount       = 0U;
    const int64_t prepRc = validateScmSendRequest(ctx, *entry, ctrlLen, dupEntries, fdCount);
    if (prepRc != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(prepRc);
        return;
    }
    int32_t targetId   = -1;
    const int64_t sent = sendScmPayload(ctx, *entry, payloadLen, targetId);
    ctx.rep.regs[1]    = (entry->flags & victorios::fs::kOpenNonBlock) != 0U ? 1ULL : 0ULL;
    if (sent < 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(sent);
        return;
    }
    const int64_t enqRc = enqueueScmAfterSend(targetId, dupEntries, fdCount);
    ctx.rep.regs[0]     = static_cast<uint64_t>(enqRc < 0LL ? enqRc : sent);
}

/// @brief Receive payload bytes for `SockRecvMsg` into `clientBuf->data + kMaxScmWireControlBytes`.
/// @param ctx Active request context.
/// @param entry Receiving socket descriptor entry.
/// @param maxPayload Maximum payload bytes to read.
/// @param peek True when `MSG_PEEK` leaves payload queued.
/// @param outRcvTimeoutMs Output receive timeout milliseconds on `kErrAgain`.
/// @return Bytes read, `0` on EOF or pending rights, or negative kernel errno.
/// @satisfies VICTORIOS-CORE-002-08
static int64_t recvScmPayload(RequestContext& ctx, const victorios::sys::FdEntry& entry, size_t maxPayload, bool peek,
    uint64_t& outRcvTimeoutMs) noexcept
{
    uint8_t* dst        = ctx.clientBuf->data + victorios::net::kMaxScmWireControlBytes;
    size_t end          = 0U;
    LocalUnixPair* pair = getLocalUnixPair(entry.backendId, end);
    int64_t got         = victorios::abi::kErrAgain;
    if (pair != nullptr) {
        got = localUnixRead(*pair, end, dst, maxPayload, peek);
        if (got >= 0LL) {
            victorios::net::NetEndpointAddr unixAddr {};
            unixAddr.family = static_cast<uint16_t>(victorios::net::kAfUnix);
            copyNetEndpointToBuf(ctx.clientBuf->path, &unixAddr);
        } else if (got == victorios::abi::kErrAgain) {
            outRcvTimeoutMs = static_cast<uint64_t>(static_cast<int64_t>(pair->rcvTimeoutMs[end]));
        }
    } else {
        victorios::ipc::IpcMessage nReq {};
        victorios::ipc::IpcMessage nRep {};
        nReq.label   = static_cast<uint64_t>(victorios::ipc::NetOp::RecvFrom);
        nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry.backendId));
        nReq.regs[1] = static_cast<uint64_t>(maxPayload);
        nReq.regs[2] = peek ? 1ULL : 0ULL;
        if (victorios::user::sysIpcCallFast(posixState().activeNetEp, &nReq, &nRep) != 0LL)
            return victorios::abi::kErrInvalidArg;
        got = static_cast<int64_t>(nRep.regs[0]);
        if (got >= 0LL) {
            copyNetEndpointToBuf(ctx.clientBuf->path, ctx.netBuf->path);
            if (got > 0LL)
                copySpan(dst, ctx.netBuf->data, static_cast<size_t>(got));
        } else if (got == victorios::abi::kErrAgain) {
            outRcvTimeoutMs = nRep.regs[1];
        } else {
            // Other errors return unchanged without timeout metadata.
        }
    }
    if ((got == victorios::abi::kErrAgain) && hasPendingUnixScmRights(entry.backendId))
        return 0LL;
    return got;
}

/// @brief Install queued `SCM_RIGHTS` descriptors into `ctx.proc->fds` with rollback on `EMFILE`.
/// @param ctx Active request context.
/// @param bundle Queued bundle to install (already popped when `!peek`).
/// @param maxCtrl Caller control buffer byte capacity.
/// @param flags Receive flags (`MSG_PEEK`, `MSG_CMSG_CLOEXEC`, `MSG_CMSG_CLOFORK`).
/// @param outMsgFlags Output `msg_flags` updated with `MSG_CTRUNC` on truncation.
/// @return Encoded wire control bytes written to `ctx.clientBuf->data`, or negative errno.
/// @satisfies VICTORIOS-CORE-002-08
static int64_t installScmBundle(RequestContext& ctx, const victorios::net::ScmRightsBundle& bundle, size_t maxCtrl,
    uint32_t flags, uint32_t& outMsgFlags) noexcept
{
    const bool peek      = (flags & victorios::net::kWireMsgPeek) != 0U;
    const bool cloexec   = (flags & victorios::net::kWireMsgCmsgCloexec) != 0U;
    const bool clofork   = (flags & victorios::net::kWireMsgCmsgClofork) != 0U;
    bool truncated       = false;
    const size_t deliver = victorios::net::computeScmDeliverCount(bundle.fdCount, maxCtrl, truncated);
    if (truncated)
        outMsgFlags |= victorios::net::kWireMsgCtrunc;
    if ((ctx.proc->fds.openCount() + deliver) > ctx.proc->rlimCur[victorios::sys::kRlimitNoFile]) {
        if (!peek)
            releaseBundleRefs(bundle, 0U);
        return victorios::abi::kErrMFile;
    }
    int32_t installed[victorios::net::kMaxScmRightsFds] {};
    size_t installedCount = 0U;
    for (size_t i = 0U; i < deliver; ++i) {
        victorios::sys::FdEntry entry = bundle.entries[i];
        entry.cloexec                 = cloexec;
        entry.clofork                 = clofork;
        const int32_t newFd           = ctx.proc->fds.allocate(entry);
        if (newFd < 0) {
            for (size_t r = 0U; r < installedCount; ++r)
                (void)ctx.proc->fds.close(installed[r]);
            if (!peek)
                releaseBundleRefs(bundle, 0U);
            return victorios::abi::kErrMFile;
        }
        installed[installedCount++] = newFd;
    }
    if (peek) {
        for (size_t i = 0U; i < installedCount; ++i)
            updateVfsPipeRef(bundle.entries[i], true);
    } else if (deliver < bundle.fdCount) {
        releaseBundleRefs(bundle, deliver);
    } else {
        // Non-peeking full delivery transfers every retained reference.
    }
    return static_cast<int64_t>(victorios::net::encodeScmCmsg(ctx.clientBuf->data, maxCtrl, installed, installedCount));
}

/// @brief Handle `PosixOp::SockRecvMsg` with optional `AF_UNIX` `SCM_RIGHTS` control payload.
/// @satisfies VICTORIOS-CORE-002-05
void handleSockRecvMsg(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.getConst(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if ((entry == nullptr) || (entry->kind != victorios::sys::FdKind::Socket)) {
        ctx.rep.regs[0]
            = static_cast<uint64_t>(entry == nullptr ? victorios::abi::kErrBadCap : victorios::abi::kErrNotSock);
        return;
    }
    const size_t maxPayload = static_cast<size_t>(ctx.req.regs[2] & 0xFFFFFFFFULL);
    const size_t maxCtrl    = static_cast<size_t>(ctx.req.regs[2] >> 32U);
    if (maxPayload > victorios::net::kMaxScmWirePayloadBytes) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const uint32_t flags     = static_cast<uint32_t>(ctx.req.regs[3]);
    const bool peek          = (flags & victorios::net::kWireMsgPeek) != 0U;
    uint64_t rcvTimeoutMs    = 0ULL;
    const int64_t got        = recvScmPayload(ctx, *entry, maxPayload, peek, rcvTimeoutMs);
    const uint64_t nonBlkBit = (entry->flags & victorios::fs::kOpenNonBlock) != 0U ? 1ULL : 0ULL;
    if (got < 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(got);
        ctx.rep.regs[1] = nonBlkBit;
        ctx.rep.regs[2] = rcvTimeoutMs;
        return;
    }
    uint32_t outMsgFlags    = 0U;
    int64_t actualCtrlBytes = 0LL;
    victorios::net::ScmRightsBundle bundle {};
    const bool hasBundle = peek ? posixState().scmQueue.peekOldestForTarget(entry->backendId, bundle)
                                : posixState().scmQueue.popOldestForTarget(entry->backendId, bundle);
    if (hasBundle) {
        actualCtrlBytes = installScmBundle(ctx, bundle, maxCtrl, flags, outMsgFlags);
        if (actualCtrlBytes < 0LL) {
            ctx.rep.regs[0] = static_cast<uint64_t>(actualCtrlBytes);
            ctx.rep.regs[1] = nonBlkBit;
            ctx.rep.regs[2] = 0ULL;
            return;
        }
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(got);
    ctx.rep.regs[1] = nonBlkBit | (static_cast<uint64_t>(outMsgFlags) << 32U);
    ctx.rep.regs[2] = static_cast<uint64_t>(actualCtrlBytes);
}
