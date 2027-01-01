#include "PosixInternal.hpp"

namespace victorios::posix {
/// @brief Check whether process `pid` holds socket-capability authority for one operation.
int64_t checkProcessSocketOp(int32_t pid, uint8_t opKind, uint8_t protocol, uint32_t ipv4Host, uint16_t port) noexcept;
} // namespace victorios::posix

/// @brief Look up a socket descriptor for `ctx`, setting `EBADF` or `ENOTSOCK` on failure.
/// @param ctx Active request context.
/// @return Pointer to socket `FdEntry`, or `nullptr` after populating `ctx.rep.regs[0]`.
/// @satisfies VICTORIOS-SRV-POSIX-001-14
static const victorios::sys::FdEntry* requireSocketFd(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.getConst(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if (entry == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return nullptr;
    }
    if (entry->kind != victorios::sys::FdKind::Socket) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNotSock);
        return nullptr;
    }
    return entry;
}

/// @brief Close a `net.elf` socket handle on rollback paths.
/// @param sockId Backend socket identifier.
/// @satisfies VICTORIOS-SRV-POSIX-001-14
static void closeNetSocket(int64_t sockId) noexcept
{
    victorios::ipc::IpcMessage cReq {};
    victorios::ipc::IpcMessage cRep {};
    cReq.label   = static_cast<uint64_t>(victorios::ipc::NetOp::Close);
    cReq.regs[0] = static_cast<uint64_t>(sockId);
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
    (void)victorios::user::sysIpcCallFast(posixState().activeNetEp, &cReq, &cRep);
}

/// @brief Handle `PosixOp::Socket`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-14
static void handleSocket(RequestContext& ctx) noexcept
{
    if (ctx.proc == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    if (ctx.proc->fds.openCount() >= ctx.proc->rlimCur[victorios::sys::kRlimitNoFile]) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrMFile);
        return;
    }
    const uint32_t rawType = static_cast<uint32_t>(ctx.req.regs[2]);
    if (!victorios::sys::canCreateSocketType(static_cast<int32_t>(rawType & 0xFFU), ctx.proc->creds.isRoot())) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    if (static_cast<int32_t>(ctx.req.regs[1]) == static_cast<int32_t>(victorios::net::kAfInet)) {
        const uint8_t proto = ((rawType & 0xFFU) == 2U) ? uint8_t { 2U } : uint8_t { 1U };
        const int64_t capRc = victorios::posix::checkProcessSocketOp(ctx.proc->pid, 0U, proto, 0U, 0U);
        if (capRc != 0LL) {
            ctx.rep.regs[0] = static_cast<uint64_t>(capRc);
            return;
        }
    }
    victorios::ipc::IpcMessage nReq {};
    victorios::ipc::IpcMessage nRep {};
    nReq.label   = static_cast<uint64_t>(victorios::ipc::NetOp::Socket);
    nReq.regs[0] = ctx.req.regs[1];
    nReq.regs[1] = static_cast<uint64_t>(rawType & 0xFFU);
    nReq.regs[2] = ctx.req.regs[3];
    nReq.regs[3] = (static_cast<uint64_t>(ctx.proc->creds.euid) << 1U) | (ctx.proc->creds.isRoot() ? 1ULL : 0ULL);
    if (victorios::user::sysIpcCallFast(posixState().activeNetEp, &nReq, &nRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const int64_t sockId = static_cast<int64_t>(nRep.regs[0]);
    if (sockId < 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(sockId);
        return;
    }
    const uint32_t fdFlags = (rawType & 0x800U) != 0U ? victorios::fs::kOpenNonBlock : 0U;
    const bool cloexec     = (rawType & 0x80000U) != 0U;
    const int32_t fd       = ctx.proc->fds.allocate(victorios::sys::FdEntry {
        victorios::sys::FdKind::Socket, static_cast<int32_t>(sockId), 0ULL, fdFlags, cloexec });
    if (fd < 0) {
        closeNetSocket(sockId);
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrMFile);
        return;
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(fd);
}

/// @brief Enforce privileged-port and socket-capability rules for `AF_INET` `bind()`.
/// @param proc Requesting process state.
/// @param addr Parsed target endpoint address.
/// @return Zero when permitted, or negative kernel errno.
/// @satisfies VICTORIOS-SRV-POSIX-001-66
static int64_t checkInetBindPolicy(
    const victorios::sys::ProcessEntry* proc, const victorios::net::NetEndpointAddr& addr) noexcept
{
    if (addr.family != static_cast<uint16_t>(victorios::net::kAfInet)) {
        return 0LL;
    }
    if (!victorios::sys::canBindInetPort(addr.port, proc->creds.isRoot())) {
        return victorios::abi::kErrPermission;
    }
    return victorios::posix::checkProcessSocketOp(proc->pid, 1U, 1U, addr.ipv4, addr.port);
}

/// @brief Handle `PosixOp::Bind`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-14
static void handleBind(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry = requireSocketFd(ctx);
    if (entry == nullptr)
        return;
    size_t end = 0U;
    if ((getLocalUnixPair(entry->backendId, end) != nullptr)
        || !copyConfinedSocketAddr(ctx.proc, ctx.clientBuf, ctx.netBuf)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    victorios::net::NetEndpointAddr bindAddr {};
    copyToObject(bindAddr, ctx.netBuf->path);
    const int64_t uRc
        = checkAfUnixParentAccess(ctx.proc, ctx.vfsBuf, bindAddr, bindAddr.family == victorios::net::kAfUnix);
    if (uRc != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(uRc);
        return;
    }
    const int64_t inetRc = checkInetBindPolicy(ctx.proc, bindAddr);
    if (inetRc != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(inetRc);
        return;
    }
    victorios::ipc::IpcMessage nReq {};
    victorios::ipc::IpcMessage nRep {};
    nReq.label   = static_cast<uint64_t>(victorios::ipc::NetOp::Bind);
    nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    nReq.regs[1] = (static_cast<uint64_t>(ctx.proc->creds.euid) << 1U) | (ctx.proc->creds.isRoot() ? 1ULL : 0ULL);
    if (victorios::user::sysIpcCallFast(posixState().activeNetEp, &nReq, &nRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    ctx.rep.regs[0] = nRep.regs[0];
    if (static_cast<int64_t>(nRep.regs[0]) == 0LL)
        copyNetEndpointToBuf(ctx.clientBuf->path, ctx.netBuf->path);
}

/// @brief Handle `PosixOp::Listen`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-14
static void handleListen(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry = requireSocketFd(ctx);
    if (entry == nullptr)
        return;
    size_t end = 0U;
    if (getLocalUnixPair(entry->backendId, end) != nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    victorios::ipc::IpcMessage nReq {};
    victorios::ipc::IpcMessage nRep {};
    nReq.label      = static_cast<uint64_t>(victorios::ipc::NetOp::Listen);
    nReq.regs[0]    = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeNetEp, &nReq, &nRep) == 0LL
        ? nRep.regs[0]
        : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Handle `PosixOp::Accept`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-14
static void handleAccept(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry = requireSocketFd(ctx);
    if (entry == nullptr)
        return;
    size_t end = 0U;
    if (getLocalUnixPair(entry->backendId, end) != nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    victorios::ipc::IpcMessage nReq {};
    victorios::ipc::IpcMessage nRep {};
    nReq.label   = static_cast<uint64_t>(victorios::ipc::NetOp::Accept);
    nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    if (victorios::user::sysIpcCallFast(posixState().activeNetEp, &nReq, &nRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const int64_t newSockId = static_cast<int64_t>(nRep.regs[0]);
    if (newSockId < 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(newSockId);
        return;
    }
    const uint32_t flags   = static_cast<uint32_t>(ctx.req.regs[2]);
    const uint32_t fdFlags = (flags & 0x800U) != 0U ? victorios::fs::kOpenNonBlock : 0U;
    const bool cloexec     = (flags & 0x80000U) != 0U;
    const int32_t fd       = ctx.proc->fds.allocate(victorios::sys::FdEntry {
        victorios::sys::FdKind::Socket, static_cast<int32_t>(newSockId), 0ULL, fdFlags, cloexec });
    if (fd < 0) {
        closeNetSocket(newSockId);
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrMFile);
        return;
    }
    copyNetEndpointToBuf(ctx.clientBuf->path, ctx.netBuf->path);
    ctx.rep.regs[0] = static_cast<uint64_t>(fd);
}

/// @brief Handle `PosixOp::Connect`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-14
static void handleConnect(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry = requireSocketFd(ctx);
    if (entry == nullptr)
        return;
    size_t end = 0U;
    if (getLocalUnixPair(entry->backendId, end) != nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrIsConn);
        return;
    }
    if (!copyConfinedSocketAddr(ctx.proc, ctx.clientBuf, ctx.netBuf)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    victorios::net::NetEndpointAddr connAddr {};
    copyToObject(connAddr, ctx.netBuf->path);
    const int64_t uRc = checkAfUnixParentAccess(ctx.proc, ctx.vfsBuf, connAddr, false);
    if (uRc != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(uRc);
        return;
    }
    if ((connAddr.family == static_cast<uint16_t>(victorios::net::kAfInet)) && (ctx.proc != nullptr)) {
        const int64_t capRc
            = victorios::posix::checkProcessSocketOp(ctx.proc->pid, 2U, 1U, connAddr.ipv4, connAddr.port);
        if (capRc != 0LL) {
            ctx.rep.regs[0] = static_cast<uint64_t>(capRc);
            return;
        }
    }
    victorios::ipc::IpcMessage nReq {};
    victorios::ipc::IpcMessage nRep {};
    nReq.label      = static_cast<uint64_t>(victorios::ipc::NetOp::Connect);
    nReq.regs[0]    = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeNetEp, &nReq, &nRep) == 0LL
        ? nRep.regs[0]
        : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Handle `PosixOp::SockSend`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-14
static void handleSockSend(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry = requireSocketFd(ctx);
    if (entry == nullptr)
        return;
    const size_t len    = ctx.req.regs[2] < victorios::ipc::kIpcDataMax ? static_cast<size_t>(ctx.req.regs[2])
                                                                        : victorios::ipc::kIpcDataMax;
    size_t end          = 0U;
    LocalUnixPair* pair = getLocalUnixPair(entry->backendId, end);
    if (pair != nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(localUnixWrite(*pair, end, ctx.clientBuf->data, len));
        ctx.rep.regs[1] = (entry->flags & victorios::fs::kOpenNonBlock) != 0U ? 1ULL : 0ULL;
        return;
    }
    if (ctx.req.regs[3] != 0ULL) {
        if (!copyConfinedSocketAddr(ctx.proc, ctx.clientBuf, ctx.netBuf)) {
            ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
            return;
        }
        victorios::net::NetEndpointAddr dstAddr {};
        copyToObject(dstAddr, ctx.netBuf->path);
        const int64_t uRc = checkAfUnixParentAccess(ctx.proc, ctx.vfsBuf, dstAddr, false);
        if (uRc != 0LL) {
            ctx.rep.regs[0] = static_cast<uint64_t>(uRc);
            return;
        }
    }
    copySpan(ctx.netBuf->data, ctx.clientBuf->data, len);
    victorios::ipc::IpcMessage nReq {};
    victorios::ipc::IpcMessage nRep {};
    nReq.label      = static_cast<uint64_t>(victorios::ipc::NetOp::SendTo);
    nReq.regs[0]    = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    nReq.regs[1]    = static_cast<uint64_t>(len);
    nReq.regs[2]    = ctx.req.regs[3];
    ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeNetEp, &nReq, &nRep) == 0LL
        ? nRep.regs[0]
        : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
    ctx.rep.regs[1] = (entry->flags & victorios::fs::kOpenNonBlock) != 0U ? 1ULL : 0ULL;
}

/// @brief Drop queued `SCM_RIGHTS` bundles when a plain non-peeking `recv()` consumes data.
/// @param backendId Receiving socket backend identifier.
/// @param got Bytes received from `handleSockRecv`.
/// @param peek True when `MSG_PEEK` leaves payload and rights queued.
/// @satisfies VICTORIOS-SRV-POSIX-001-14
static void drainScmOnPlainRecv(int32_t backendId, int64_t got, bool peek) noexcept
{
    if ((got >= 0LL) && !peek && hasPendingUnixScmRights(backendId))
        drainUnixScmQueue(backendId);
}

/// @brief Handle `PosixOp::SockRecv`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-14
static void handleSockRecv(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry = requireSocketFd(ctx);
    if (entry == nullptr)
        return;
    const size_t maxBytes = ctx.req.regs[2] < victorios::ipc::kIpcDataMax ? static_cast<size_t>(ctx.req.regs[2])
                                                                          : victorios::ipc::kIpcDataMax;
    const bool peek       = (ctx.req.regs[3] & 0x02ULL) != 0ULL;
    size_t end            = 0U;
    LocalUnixPair* pair   = getLocalUnixPair(entry->backendId, end);
    if (pair != nullptr) {
        const int64_t got = localUnixRead(*pair, end, ctx.clientBuf->data, maxBytes, peek);
        drainScmOnPlainRecv(entry->backendId, got, peek);
        if (got >= 0LL) {
            victorios::net::NetEndpointAddr unixAddr {};
            unixAddr.family = static_cast<uint16_t>(victorios::net::kAfUnix);
            copyNetEndpointToBuf(ctx.clientBuf->path, &unixAddr);
        } else if (got == victorios::abi::kErrAgain) {
            ctx.rep.regs[2] = static_cast<uint64_t>(static_cast<int64_t>(pair->rcvTimeoutMs[end]));
        }
        // else: intentionally unhandled
        ctx.rep.regs[0] = static_cast<uint64_t>(got);
        ctx.rep.regs[1] = (entry->flags & victorios::fs::kOpenNonBlock) != 0U ? 1ULL : 0ULL;
        return;
    }
    victorios::ipc::IpcMessage nReq {};
    victorios::ipc::IpcMessage nRep {};
    nReq.label   = static_cast<uint64_t>(victorios::ipc::NetOp::RecvFrom);
    nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    nReq.regs[1] = static_cast<uint64_t>(maxBytes);
    nReq.regs[2] = ctx.req.regs[3];
    if (victorios::user::sysIpcCallFast(posixState().activeNetEp, &nReq, &nRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const int64_t got = static_cast<int64_t>(nRep.regs[0]);
    drainScmOnPlainRecv(entry->backendId, got, peek);
    if (got >= 0LL) {
        copyNetEndpointToBuf(ctx.clientBuf->path, ctx.netBuf->path);
        if (got > 0LL)
            copySpan(ctx.clientBuf->data, ctx.netBuf->data, static_cast<size_t>(got));
    } else if (got == victorios::abi::kErrAgain) {
        ctx.rep.regs[2] = nRep.regs[1];
    }
    // else: intentionally unhandled
    ctx.rep.regs[0] = static_cast<uint64_t>(got);
    ctx.rep.regs[1] = (entry->flags & victorios::fs::kOpenNonBlock) != 0U ? 1ULL : 0ULL;
}

/// @brief Handle `PosixOp::SockShutdown`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-66
static void handleSockShutdown(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry = requireSocketFd(ctx);
    if (entry == nullptr)
        return;
    size_t end          = 0U;
    LocalUnixPair* pair = getLocalUnixPair(entry->backendId, end);
    if (pair != nullptr) {
        const int32_t how = static_cast<int32_t>(ctx.req.regs[2]);
        if (how == victorios::net::kShutRd) {
            pair->shutRd[end] = true;
        } else if (how == victorios::net::kShutWr) {
            pair->shutWr[end] = true;
        } else if (how == victorios::net::kShutRdWr) {
            pair->shutRd[end] = true;
            pair->shutWr[end] = true;
        } else {
            ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
            return;
        }
        ctx.rep.regs[0] = 0ULL;
        return;
    }
    victorios::ipc::IpcMessage nReq {};
    victorios::ipc::IpcMessage nRep {};
    nReq.label      = static_cast<uint64_t>(victorios::ipc::NetOp::Shutdown);
    nReq.regs[0]    = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    nReq.regs[1]    = ctx.req.regs[2];
    ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeNetEp, &nReq, &nRep) == 0LL
        ? nRep.regs[0]
        : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Shared implementation for `getsockname` and `getpeername`.
/// @param ctx Active request context.
/// @param netOp Target `NetOp::SockName` or `NetOp::PeerName`.
/// @satisfies VICTORIOS-SRV-POSIX-001-46
static void handleSockOrPeerName(RequestContext& ctx, victorios::ipc::NetOp netOp) noexcept
{
    const victorios::sys::FdEntry* entry = requireSocketFd(ctx);
    if (entry == nullptr)
        return;
    size_t end = 0U;
    if (getLocalUnixPair(entry->backendId, end) != nullptr) {
        victorios::net::NetEndpointAddr unixAddr {};
        unixAddr.family = static_cast<uint16_t>(victorios::net::kAfUnix);
        copyNetEndpointToBuf(ctx.clientBuf->path, &unixAddr);
        ctx.rep.regs[0] = 0ULL;
        return;
    }
    victorios::ipc::IpcMessage nReq {};
    victorios::ipc::IpcMessage nRep {};
    nReq.label   = static_cast<uint64_t>(netOp);
    nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    if (victorios::user::sysIpcCallFast(posixState().activeNetEp, &nReq, &nRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    ctx.rep.regs[0] = nRep.regs[0];
    if (static_cast<int64_t>(nRep.regs[0]) == 0LL)
        copyNetEndpointToBuf(ctx.clientBuf->path, ctx.netBuf->path);
}

/// @brief Handle `PosixOp::SockName`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-46
static void handleSockName(RequestContext& ctx) noexcept
{
    handleSockOrPeerName(ctx, victorios::ipc::NetOp::SockName);
}

/// @brief Handle `PosixOp::PeerName`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-46
static void handlePeerName(RequestContext& ctx) noexcept
{
    handleSockOrPeerName(ctx, victorios::ipc::NetOp::PeerName);
}

/// @brief Handle `PosixOp::GetSockOpt`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-46
static void handleGetSockOpt(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry = requireSocketFd(ctx);
    if (entry == nullptr)
        return;
    size_t end                = 0U;
    const LocalUnixPair* pair = getLocalUnixPair(entry->backendId, end);
    if (pair != nullptr) {
        const int32_t level   = static_cast<int32_t>(ctx.req.regs[2]);
        const int32_t optName = static_cast<int32_t>(ctx.req.regs[3]);
        ctx.rep.regs[0]       = 0ULL;
        ctx.rep.regs[1]       = 0ULL;
        if (level == victorios::net::kSolSocket) {
            if (optName == victorios::net::kSoType)
                ctx.rep.regs[1] = static_cast<uint64_t>(victorios::net::kSockStream);
            else if (optName == victorios::net::kSoDomain)
                ctx.rep.regs[1] = static_cast<uint64_t>(victorios::net::kAfUnix);
            else if ((optName == victorios::net::kSoSndBuf) || (optName == victorios::net::kSoRcvBuf))
                ctx.rep.regs[1] = static_cast<uint64_t>(victorios::fs::kPipeCapacity);
            else if ((optName == victorios::net::kSoRcvTimeoOld) || (optName == victorios::net::kSoRcvTimeoNew))
                ctx.rep.regs[1] = static_cast<uint64_t>(static_cast<int64_t>(pair->rcvTimeoutMs[end]));
        }
        return;
    }
    victorios::ipc::IpcMessage nReq {};
    victorios::ipc::IpcMessage nRep {};
    nReq.label   = static_cast<uint64_t>(victorios::ipc::NetOp::GetSockOpt);
    nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    nReq.regs[1] = ctx.req.regs[2];
    nReq.regs[2] = ctx.req.regs[3];
    if (victorios::user::sysIpcCallFast(posixState().activeNetEp, &nReq, &nRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    ctx.rep.regs[0] = nRep.regs[0];
    ctx.rep.regs[1] = nRep.regs[1];
}

/// @brief Handle `PosixOp::SetSockOpt`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-46
static void handleSetSockOpt(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry = requireSocketFd(ctx);
    if (entry == nullptr)
        return;
    int32_t optVal = 0;
    copyToObject(optVal, ctx.clientBuf->data);
    size_t end          = 0U;
    LocalUnixPair* pair = getLocalUnixPair(entry->backendId, end);
    if (pair != nullptr) {
        const int32_t level   = static_cast<int32_t>(ctx.req.regs[2]);
        const int32_t optName = static_cast<int32_t>(ctx.req.regs[3]);
        if ((level == victorios::net::kSolSocket)
            && ((optName == victorios::net::kSoRcvTimeoOld) || (optName == victorios::net::kSoRcvTimeoNew))) {
            pair->rcvTimeoutMs[end] = optVal > 0 ? optVal : 0;
        }
        ctx.rep.regs[0] = 0ULL;
        return;
    }
    victorios::ipc::IpcMessage nReq {};
    victorios::ipc::IpcMessage nRep {};
    nReq.label      = static_cast<uint64_t>(victorios::ipc::NetOp::SetSockOpt);
    nReq.regs[0]    = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    nReq.regs[1]    = ctx.req.regs[2];
    nReq.regs[2]    = ctx.req.regs[3];
    nReq.regs[3]    = static_cast<uint64_t>(static_cast<int64_t>(optVal));
    ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeNetEp, &nReq, &nRep) == 0LL
        ? nRep.regs[0]
        : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Allocate an in-process `AF_UNIX` stream socketpair when a local slot is free.
/// @param ctx Active request context.
/// @param fdFlags Open flags applied to both descriptors.
/// @param cloexec Close-on-exec flag applied to both descriptors.
/// @return True when handled locally (success or `EMFILE`).
/// @satisfies VICTORIOS-SRV-POSIX-001-46
static bool tryAllocLocalSocketPair(RequestContext& ctx, uint32_t fdFlags, bool cloexec) noexcept
{
    PosixServerState& st = posixState();
    for (size_t i = 0U; i < kMaxLocalUnixPairs; ++i) {
        if (st.localUnixPairs[i].active)
            continue;
        st.localUnixPairs[i].open();
        const int32_t baseId = kLocalUnixSockIdBase + static_cast<int32_t>(i * 2U);
        const int32_t fdA    = ctx.proc->fds.allocate(
            victorios::sys::FdEntry { victorios::sys::FdKind::Socket, baseId, 0ULL, fdFlags, cloexec });
        const int32_t fdB = fdA >= 0 ? ctx.proc->fds.allocate(victorios::sys::FdEntry {
                                           victorios::sys::FdKind::Socket, baseId + 1, 0ULL, fdFlags, cloexec })
                                     : -1;
        if ((fdA < 0) || (fdB < 0)) {
            if (fdA >= 0)
                (void)ctx.proc->fds.close(fdA);
            st.localUnixPairs[i].reset();
            ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrMFile);
            return true;
        }
        ctx.rep.regs[0] = 0ULL;
        ctx.rep.regs[1] = static_cast<uint64_t>(fdA);
        ctx.rep.regs[2] = static_cast<uint64_t>(fdB);
        return true;
    }
    return false;
}

/// @brief Allocate a connected socketpair via `net.elf` and install both descriptors.
/// @param ctx Active request context.
/// @param rawType Raw socket type and flags word.
/// @param fdFlags Open flags applied to both descriptors.
/// @param cloexec Close-on-exec flag applied to both descriptors.
/// @satisfies VICTORIOS-SRV-POSIX-001-46
static void allocNetSocketPair(RequestContext& ctx, uint32_t rawType, uint32_t fdFlags, bool cloexec) noexcept
{
    victorios::ipc::IpcMessage nReq {};
    victorios::ipc::IpcMessage nRep {};
    nReq.label   = static_cast<uint64_t>(victorios::ipc::NetOp::SocketPair);
    nReq.regs[0] = ctx.req.regs[1];
    nReq.regs[1] = static_cast<uint64_t>(rawType & 0xFFU);
    if (victorios::user::sysIpcCallFast(posixState().activeNetEp, &nReq, &nRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    if (static_cast<int64_t>(nRep.regs[0]) < 0LL) {
        ctx.rep.regs[0] = nRep.regs[0];
        return;
    }
    const int32_t sA  = static_cast<int32_t>(static_cast<int64_t>(nRep.regs[1]));
    const int32_t sB  = static_cast<int32_t>(static_cast<int64_t>(nRep.regs[2]));
    const int32_t fdA = ctx.proc->fds.allocate(
        victorios::sys::FdEntry { victorios::sys::FdKind::Socket, sA, 0ULL, fdFlags, cloexec });
    const int32_t fdB = fdA >= 0
        ? ctx.proc->fds.allocate(victorios::sys::FdEntry { victorios::sys::FdKind::Socket, sB, 0ULL, fdFlags, cloexec })
        : -1;
    if ((fdA < 0) || (fdB < 0)) {
        if (fdA >= 0)
            (void)ctx.proc->fds.close(fdA);
        closeNetSocket(sA);
        closeNetSocket(sB);
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrMFile);
        return;
    }
    ctx.rep.regs[0] = 0ULL;
    ctx.rep.regs[1] = static_cast<uint64_t>(fdA);
    ctx.rep.regs[2] = static_cast<uint64_t>(fdB);
}

/// @brief Handle `PosixOp::SocketPair`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-46
static void handleSocketPair(RequestContext& ctx) noexcept
{
    if (ctx.proc == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    if (ctx.proc->fds.openCount() + 2U > ctx.proc->rlimCur[victorios::sys::kRlimitNoFile]) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrMFile);
        return;
    }
    const uint32_t rawType = static_cast<uint32_t>(ctx.req.regs[2]);
    const int32_t baseType = static_cast<int32_t>(rawType & 0xFFU);
    if (!victorios::sys::canCreateSocketType(baseType, ctx.proc->creds.isRoot())) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    if (static_cast<int32_t>(ctx.req.regs[1]) != victorios::net::kAfUnix) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrAfNoSupport);
        return;
    }
    const uint32_t fdFlags = (rawType & 0x800U) != 0U ? victorios::fs::kOpenNonBlock : 0U;
    const bool cloexec     = (rawType & 0x80000U) != 0U;
    if ((baseType == victorios::net::kSockStream) && tryAllocLocalSocketPair(ctx, fdFlags, cloexec))
        return;
    allocNetSocketPair(ctx, rawType, fdFlags, cloexec);
}

/// @brief Dispatch socket and loopback networking operations.
/// @satisfies VICTORIOS-SRV-POSIX-001-46
bool dispatchNetOp(victorios::ipc::PosixOp op, RequestContext& ctx) noexcept
{
    static constexpr PosixOpRoute kRoutes[] = {
        { victorios::ipc::PosixOp::Socket, &handleSocket },
        { victorios::ipc::PosixOp::Bind, &handleBind },
        { victorios::ipc::PosixOp::Listen, &handleListen },
        { victorios::ipc::PosixOp::Accept, &handleAccept },
        { victorios::ipc::PosixOp::Connect, &handleConnect },
        { victorios::ipc::PosixOp::SockSend, &handleSockSend },
        { victorios::ipc::PosixOp::SockRecv, &handleSockRecv },
        { victorios::ipc::PosixOp::SockSendMsg, &handleSockSendMsg },
        { victorios::ipc::PosixOp::SockRecvMsg, &handleSockRecvMsg },
        { victorios::ipc::PosixOp::SockShutdown, &handleSockShutdown },
        { victorios::ipc::PosixOp::SockName, &handleSockName },
        { victorios::ipc::PosixOp::PeerName, &handlePeerName },
        { victorios::ipc::PosixOp::GetSockOpt, &handleGetSockOpt },
        { victorios::ipc::PosixOp::SetSockOpt, &handleSetSockOpt },
        { victorios::ipc::PosixOp::SocketPair, &handleSocketPair },
    };
    return dispatchOpTable(op, ctx, kRoutes, sizeof(kRoutes) / sizeof(kRoutes[0]));
}
