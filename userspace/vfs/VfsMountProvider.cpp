#include "SyscallStubs.hpp"
#include "victorios/abi/Syscall.hpp"
#include "victorios/fs/MountProviderOps.hpp"
#include "victorios/fs/VfsTypes.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"
#include "victorios/sys/Credentials.hpp"

#include <stddef.h>
#include <stdint.h>

static_assert(sizeof(victorios::ipc::VfsCallerCreds) <= 84U, "VfsCallerCreds must leave 4 B for callerPid");

/// @brief Open file or directory handle bound to an external Ring-3 mount provider.
/// @satisfies VICTORIOS-CORE-004-03
struct ExtMountOpenHandle {
    /// @brief Construct an empty external mount open handle slot.
    constexpr ExtMountOpenHandle() noexcept = default;
    /// @brief Active allocation flag.
    bool used { false };
    /// @brief True once the owning mount disconnected or unmounted.
    bool disconnected { false };
    /// @brief External mount slot identifier in `[0, kMaxExternalMounts)`.
    uint32_t mountId { 0U };
    /// @brief Provider-assigned opaque handle value.
    uint64_t providerHandle { 0ULL };
    /// @brief Reference count across `dup` and `fork`.
    uint32_t refCount { 0U };
    /// @brief Entry kind returned by the provider (`1` file, `2` directory, `4` symlink).
    uint32_t kind { 1U };
    /// @brief Cached canonical full path for `GetPath`.
    char fullPath[victorios::fs::kMaxMountPathLen] {};
    /// @brief Cached mount-relative path for handle metadata calls.
    char relPath[victorios::fs::kMaxMountPathLen] {};
};

/// @brief Singleton container holding external mount registrations and open handles in `vfs.elf`.
/// @satisfies VICTORIOS-CORE-004-03
struct VfsExtMountState {
    /// @brief Construct an empty external mount state container.
    constexpr VfsExtMountState() noexcept = default;
    /// @brief Registered external Ring-3 mount prefixes.
    victorios::fs::ExternalMountTable mounts {};
    /// @brief Open file or directory handles across all external mount providers.
    ExtMountOpenHandle handles[victorios::fs::kMaxExtMountHandles] {};
};

/// @brief Return the process-wide external mount state singleton in `vfs.elf`.
/// @return Reference to the static `VfsExtMountState` instance.
/// @satisfies VICTORIOS-CORE-004-03
static VfsExtMountState& extMountState() noexcept
{
    static VfsExtMountState state {};
    return state;
}

/// @brief Path-operation context bundled for `applyPathMountReply`.
/// @satisfies VICTORIOS-CORE-004-03
struct PathMountReplyCtx {
    /// @brief Incoming `VfsOp` opcode.
    victorios::ipc::VfsOp op { victorios::ipc::VfsOp::Stat };
    /// @brief Target external mount slot identifier.
    uint32_t mountId { 0U };
    /// @brief Full canonical POSIX path.
    victorios::types::StringView fullPath {};
    /// @brief Stripped mount-relative path.
    victorios::types::StringView relPath {};
};

/// @brief Byte offset of the completed provider envelope inside `SharedIpcBuffer::data`.
inline constexpr size_t kEnvelopeOffset
    = victorios::ipc::kIpcPayloadMax - sizeof(victorios::fs::MountCompletedEnvelope);

/// @brief Read caller Process Identifier (`PID`) stamped by `posix.elf` in the reserved credentials tail.
/// @param posixBuf Shared IPC buffer between `posix.elf` and `vfs.elf`.
/// @return Signed caller process identifier.
/// @satisfies VICTORIOS-CORE-004-03
static int32_t readCallerPid(const victorios::ipc::SharedIpcBuffer* posixBuf) noexcept
{
    int32_t pid = 0;
    __builtin_memcpy(&pid, posixBuf->data + victorios::ipc::kIpcPayloadMax + 84U, sizeof(pid));
    return pid;
}

/// @brief Copy a bounded string slice into a null-terminated destination buffer.
/// @param dst Destination character buffer.
/// @param cap Capacity of `dst` including null terminator.
/// @param src Source string slice.
/// @return Byte count copied excluding null terminator.
/// @satisfies VICTORIOS-CORE-004-03
static size_t copyBoundedStr(char* dst, size_t cap, victorios::types::StringView src) noexcept
{
    if (cap == 0U)
        return 0U;
    const size_t n = src.size() < (cap - 1U) ? src.size() : (cap - 1U);
    for (size_t i = 0U; i < n; ++i)
        dst[i] = src[i];
    dst[n] = '\0';
    return n;
}

/// @brief Return bounded length of a null-terminated character array.
/// @param s Character array pointer.
/// @param cap Maximum bytes to inspect.
/// @return String length strictly less than `cap` when terminated.
/// @satisfies VICTORIOS-CORE-004-03
static size_t boundedStrLen(const char* s, size_t cap) noexcept
{
    size_t n = 0U;
    while ((n < cap) && (s[n] != '\0'))
        ++n;
    return n;
}

/// @brief Mark all open handles targeting `mountId` as disconnected.
/// @param mountId Unmounted external mount slot identifier.
/// @satisfies VICTORIOS-CORE-004-03
static void markMountHandlesDisconnected(uint32_t mountId) noexcept
{
    VfsExtMountState& st = extMountState();
    for (size_t i = 0U; i < victorios::fs::kMaxExtMountHandles; ++i) {
        if (st.handles[i].used && (st.handles[i].mountId == mountId))
            st.handles[i].disconnected = true;
    }
}

/// @brief Look up an external open handle from `nodeIdx`.
/// @param nodeIdx Handle index expected to be `>= kExtMountHandleBase`.
/// @return Active handle pointer, or `nullptr` when out of range or unused.
/// @satisfies VICTORIOS-CORE-004-03
static ExtMountOpenHandle* getExtMountHandle(int32_t nodeIdx) noexcept
{
    if (nodeIdx < victorios::fs::kExtMountHandleBase)
        return nullptr;
    const size_t idx     = static_cast<size_t>(nodeIdx - victorios::fs::kExtMountHandleBase);
    VfsExtMountState& st = extMountState();
    if ((idx >= victorios::fs::kMaxExtMountHandles) || !st.handles[idx].used)
        return nullptr;
    return &st.handles[idx];
}

/// @brief Allocate an open handle slot for an external mount provider.
/// @param mountId Owning external mount slot identifier.
/// @param provHandle Opaque handle assigned by the provider daemon.
/// @param kind Node kind code returned by the provider.
/// @param fullPath Canonical full POSIX path.
/// @param relPath Stripped mount-relative path.
/// @return Handle index `>= kExtMountHandleBase`, or `kErrMFile` when full.
/// @satisfies VICTORIOS-CORE-004-03
static int32_t allocExtMountHandle(uint32_t mountId, uint64_t provHandle, uint32_t kind,
    victorios::types::StringView fullPath, victorios::types::StringView relPath) noexcept
{
    VfsExtMountState& st = extMountState();
    for (size_t i = 0U; i < victorios::fs::kMaxExtMountHandles; ++i) {
        if (st.handles[i].used)
            continue;
        ExtMountOpenHandle& h = st.handles[i];
        h                     = ExtMountOpenHandle {};
        h.used                = true;
        h.mountId             = mountId;
        h.providerHandle      = provHandle;
        h.refCount            = 1U;
        h.kind                = kind != 0U ? kind : 1U;
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - bounded copy into pre-validated destination buffer
        (void)copyBoundedStr(h.fullPath, sizeof(h.fullPath), fullPath);
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - bounded copy into pre-validated destination buffer
        (void)copyBoundedStr(h.relPath, sizeof(h.relPath), relPath);
        return victorios::fs::kExtMountHandleBase + static_cast<int32_t>(i);
    }
    return static_cast<int32_t>(victorios::abi::kErrMFile);
}

/// @brief Return true when at least one external Ring-3 mount is active.
/// @return True when callers disable the fast-path read bypass.
/// @satisfies VICTORIOS-CORE-004-09
bool hasActiveExternalMounts() noexcept
{
    return extMountState().mounts.hasActiveMounts();
}

/// @brief Convert provider reply metadata into a `VfsStat` structure.
/// @param rep Completed provider reply record.
/// @param mountId Owning external mount identifier.
/// @return Populated `VfsStat` metadata.
/// @satisfies VICTORIOS-CORE-004-08
static victorios::fs::VfsStat buildExtVfsStat(const victorios::fs::MountWireRep& rep, uint32_t mountId) noexcept
{
    victorios::fs::VfsStat st {};
    st.kind      = static_cast<victorios::fs::NodeKind>(rep.kind != 0U ? rep.kind : 1U);
    st.mode      = rep.mode != 0U ? rep.mode : 0x1A4U;
    st.sizeBytes = rep.sizeBytes;
    st.inode     = static_cast<uint32_t>(rep.inode);
    st.dev       = 100U + mountId;
    st.nlink     = 1U;
    return st;
}

/// @brief Serialise extended stat metadata and reply registers into `rep`.
/// @param posixBuf Shared IPC buffer between `posix.elf` and `vfs.elf`.
/// @param rep Outgoing IPC reply message.
/// @param st Populated `VfsStat` record.
/// @satisfies VICTORIOS-CORE-004-08
static void fillExtStatReply(victorios::ipc::SharedIpcBuffer* posixBuf, victorios::ipc::IpcMessage& rep,
    const victorios::fs::VfsStat& st) noexcept
{
    victorios::ipc::StatExtMeta meta {};
    meta.dev   = st.dev;
    meta.nlink = st.nlink;
    __builtin_memcpy(posixBuf->data, &meta, sizeof(meta));
    rep.regs[0] = 0ULL;
    rep.regs[1] = static_cast<uint64_t>(st.kind) | (static_cast<uint64_t>(st.deviceKind) << 8U)
        | (static_cast<uint64_t>(st.mode) << 16U);
    rep.regs[2] = st.sizeBytes;
    rep.regs[3] = static_cast<uint64_t>(st.inode);
}

/// @brief Check and consume a completed provider reply envelope from `posixBuf->data`.
/// @param posixBuf Shared IPC buffer carrying optional completion envelope.
/// @param outRep Receives the completed provider reply when present.
/// @return True when a valid completed envelope was consumed.
/// @satisfies VICTORIOS-CORE-004-08
static bool consumeCompletedEnvelope(
    victorios::ipc::SharedIpcBuffer* posixBuf, victorios::fs::MountWireRep& outRep) noexcept
{
    victorios::fs::MountCompletedEnvelope env {};
    __builtin_memcpy(&env, posixBuf->data + kEnvelopeOffset, sizeof(env));
    if (env.magic != victorios::fs::kMountCompletedMagic)
        return false;
    const uint64_t zero = 0ULL;
    __builtin_memcpy(posixBuf->data + kEnvelopeOffset, &zero, sizeof(zero));
    outRep = env.rep;
    return true;
}

/// @brief Populate a deferred `MountWireReq` and return `kVfsDeferredMountWait` to `posix.elf`.
/// @param posixBuf Shared IPC buffer between `posix.elf` and `vfs.elf`.
/// @param rep Outgoing IPC reply message.
/// @param mountId Target external mount slot identifier.
/// @param wireReq Populated request record written to `posixBuf->data`.
/// @satisfies VICTORIOS-CORE-004-08
static void deferMountRequest(victorios::ipc::SharedIpcBuffer* posixBuf, victorios::ipc::IpcMessage& rep,
    uint32_t mountId, const victorios::fs::MountWireReq& wireReq) noexcept
{
    __builtin_memcpy(posixBuf->data, &wireReq, sizeof(wireReq));
    rep.regs[0] = static_cast<uint64_t>(victorios::fs::kVfsDeferredMountWait);
    rep.regs[1] = static_cast<uint64_t>(mountId);
}

/// @brief Apply a completed provider reply for path-based external mount operations.
/// @param pctx Path operation context carrying opcode, mount slot, and paths.
/// @param posixBuf Shared IPC buffer.
/// @param req Incoming request message.
/// @param rep Outgoing reply message.
/// @param provRep Completed reply from the provider daemon.
/// @satisfies VICTORIOS-CORE-004-08
static void applyPathMountReply(const PathMountReplyCtx& pctx, victorios::ipc::SharedIpcBuffer* posixBuf,
    const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep,
    const victorios::fs::MountWireRep& provRep) noexcept
{
    if (provRep.status < 0LL) {
        rep.regs[0] = static_cast<uint64_t>(provRep.status);
        return;
    }
    if (pctx.op == victorios::ipc::VfsOp::Open) {
        const victorios::fs::VfsStat st = buildExtVfsStat(provRep, pctx.mountId);

        const int32_t h = allocExtMountHandle(pctx.mountId, provRep.handle, provRep.kind, pctx.fullPath, pctx.relPath);
        rep.regs[0]     = h >= 0 ? 0ULL : static_cast<uint64_t>(static_cast<int64_t>(h));
        rep.regs[1]     = static_cast<uint64_t>(static_cast<int64_t>(h));
        rep.regs[2]     = static_cast<uint64_t>(st.kind) | (static_cast<uint64_t>(st.mode) << 16U);
        return;
    }
    if ((pctx.op == victorios::ipc::VfsOp::Stat) || (pctx.op == victorios::ipc::VfsOp::Lstat)) {
        fillExtStatReply(posixBuf, rep, buildExtVfsStat(provRep, pctx.mountId));
        return;
    }
    if (pctx.op == victorios::ipc::VfsOp::Readlink) {
        const size_t cap = req.regs[1] < victorios::ipc::kIpcPayloadMax ? static_cast<size_t>(req.regs[1])
                                                                        : victorios::ipc::kIpcPayloadMax;
        const size_t n   = boundedStrLen(provRep.name, sizeof(provRep.name));
        const size_t c   = n < cap ? n : cap;
        if (c > 0U)
            __builtin_memcpy(posixBuf->data, provRep.name, c);
        rep.regs[0] = static_cast<uint64_t>(c);
        return;
    }
    rep.regs[0] = static_cast<uint64_t>(provRep.status);
}

/// @brief Map a path-based `VfsOp` to its corresponding `MountWireOp`.
/// @param op Incoming `VfsOp` opcode.
/// @return Matching `MountWireOp`, or `MountWireOp::None` when unsupported.
/// @satisfies VICTORIOS-CORE-004-08
static victorios::fs::MountWireOp mapPathVfsOp(victorios::ipc::VfsOp op) noexcept
{
    using victorios::fs::MountWireOp;
    using victorios::ipc::VfsOp;
    switch (op) {
    case VfsOp::Open:
        return MountWireOp::Open;
    case VfsOp::Stat:
    case VfsOp::Lstat:
        return MountWireOp::Stat;
    case VfsOp::Readlink:
        return MountWireOp::Readlink;
    case VfsOp::Mkdir:
        return MountWireOp::Mkdir;
    case VfsOp::Unlink:
        return MountWireOp::Unlink;
    case VfsOp::Rmdir:
        return MountWireOp::Rmdir;
    default:
        return MountWireOp::None;
    }
}

/// @brief Handle `VfsOp::MountRegister` verifying root privileges.
/// @param req Incoming request message (`regs[0] = pathLen`, `regs[1] = mountId`, `regs[2] = flags`).
/// @param rep Outgoing reply message.
/// @param posixBuf Shared IPC buffer containing mount prefix in `path`.
/// @satisfies VICTORIOS-CORE-004-08
void handleMountRegister(const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep,
    victorios::ipc::SharedIpcBuffer* posixBuf) noexcept
{
    const victorios::sys::ProcessCredentials creds = victorios::sys::readCallerCreds(*posixBuf);
    if (!creds.isRoot()) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    const victorios::types::StringView prefix
        = victorios::ipc::readPathFromBuffer(*posixBuf, static_cast<size_t>(req.regs[0]));
    const int32_t ownerPid = readCallerPid(posixBuf);
    rep.regs[0]            = static_cast<uint64_t>(extMountState().mounts.registerMount(
        static_cast<uint32_t>(req.regs[1]), prefix, ownerPid, static_cast<uint32_t>(req.regs[2])));
}

/// @brief Handle `VfsOp::MountUnregister` by prefix (`regs[0] == 0`) or slot (`regs[0] == 1`).
/// @param req Incoming request message.
/// @param rep Outgoing reply message (`regs[1]` receives the unmounted slot ID).
/// @param posixBuf Shared IPC buffer carrying optional prefix in `path`.
/// @satisfies VICTORIOS-CORE-004-08
void handleMountUnregister(const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep,
    victorios::ipc::SharedIpcBuffer* posixBuf) noexcept
{
    const victorios::sys::ProcessCredentials creds = victorios::sys::readCallerCreds(*posixBuf);
    if (!creds.isRoot()) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    uint32_t mountId = 0U;
    int64_t rc       = 0LL;
    if (req.regs[0] == 1ULL) {
        mountId = static_cast<uint32_t>(req.regs[1]);
        rc      = extMountState().mounts.unregisterById(mountId);
    } else {
        const victorios::types::StringView prefix
            = victorios::ipc::readPathFromBuffer(*posixBuf, static_cast<size_t>(req.regs[1]));
        rc = extMountState().mounts.unregisterByPrefix(prefix, mountId);
    }
    if (rc == 0LL) {
        markMountHandlesDisconnected(mountId);
        rep.regs[1] = static_cast<uint64_t>(mountId);
    }
    rep.regs[0] = static_cast<uint64_t>(rc);
}

/// @brief Handle non-provider local operations on open external mount handles.
/// @param op Incoming `VfsOp` opcode.
/// @param h Active external mount open handle.
/// @param posixBuf Shared IPC buffer.
/// @param rep Outgoing reply message.
/// @return True when handled locally without contacting the provider daemon.
/// @satisfies VICTORIOS-CORE-004-08
static bool tryHandleExtHandleLocal(victorios::ipc::VfsOp op, ExtMountOpenHandle& h,
    victorios::ipc::SharedIpcBuffer* posixBuf, victorios::ipc::IpcMessage& rep) noexcept
{
    using victorios::ipc::VfsOp;
    if (op == VfsOp::Close) {
        if (h.refCount > 1U)
            --h.refCount;
        else
            h = ExtMountOpenHandle {};
        rep.regs[0] = 0ULL;
        return true;
    }
    if (op == VfsOp::AddRef) {
        ++h.refCount;
        rep.regs[0] = 0ULL;
        return true;
    }
    if (op == VfsOp::GetPath) {
        const size_t n = boundedStrLen(h.fullPath, sizeof(h.fullPath));
        rep.regs[0]    = static_cast<uint64_t>(
            copyBoundedStr(posixBuf->path, victorios::ipc::kIpcPathMax, victorios::types::StringView(h.fullPath, n)));
        return true;
    }
    if ((op == VfsOp::Fchmod) || (op == VfsOp::Fchown) || (op == VfsOp::Futimens)) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrOpNotSupp);
        return true;
    }
    return false;
}

/// @brief Apply a completed provider reply for handle-based external mount operations.
/// @param op Incoming `VfsOp` opcode.
/// @param h Active external mount open handle.
/// @param posixBuf Shared IPC buffer.
/// @param rep Outgoing reply message.
/// @param provRep Completed reply from the provider daemon.
/// @satisfies VICTORIOS-CORE-004-09
static void applyHandleMountReply(victorios::ipc::VfsOp op, const ExtMountOpenHandle& h,
    victorios::ipc::SharedIpcBuffer* posixBuf, victorios::ipc::IpcMessage& rep,
    const victorios::fs::MountWireRep& provRep) noexcept
{
    if (provRep.status < 0LL) {
        rep.regs[0] = static_cast<uint64_t>(provRep.status);
        return;
    }
    if (op == victorios::ipc::VfsOp::Fstat) {
        fillExtStatReply(posixBuf, rep, buildExtVfsStat(provRep, h.mountId));
        return;
    }
    if (op == victorios::ipc::VfsOp::ReadDir) {
        if (provRep.status == 0LL) {
            rep.regs[0] = 0ULL;
            return;
        }
        const size_t n = boundedStrLen(provRep.name, sizeof(provRep.name));
        rep.regs[0]    = static_cast<uint64_t>(
            copyBoundedStr(posixBuf->path, victorios::ipc::kIpcPathMax, victorios::types::StringView(provRep.name, n)));
        rep.regs[1] = static_cast<uint64_t>(provRep.kind != 0U ? provRep.kind : 1U);
        rep.regs[2] = provRep.inode;
        return;
    }
    rep.regs[0] = static_cast<uint64_t>(provRep.status);
}

/// @brief Build a `MountWireReq` for a handle-based external mount operation.
/// @param op Incoming `VfsOp` opcode.
/// @param h Active external mount open handle.
/// @param req Incoming IPC request message.
/// @param creds Calling process credentials.
/// @param outReq Output wire request record.
/// @return True when `op` maps to a provider handle Remote Procedure Call (`RPC`).
/// @satisfies VICTORIOS-CORE-004-09
static bool buildHandleWireReq(victorios::ipc::VfsOp op, const ExtMountOpenHandle& h,
    const victorios::ipc::IpcMessage& req, const victorios::sys::ProcessCredentials& creds,
    victorios::fs::MountWireReq& outReq) noexcept
{
    using victorios::fs::MountWireOp;
    using victorios::ipc::VfsOp;
    outReq         = victorios::fs::MountWireReq {};
    outReq.handle  = h.providerHandle;
    outReq.uid     = creds.euid;
    outReq.gid     = creds.egid;
    outReq.pathLen = static_cast<uint32_t>(copyBoundedStr(outReq.relPath, sizeof(outReq.relPath),
        victorios::types::StringView(h.relPath, boundedStrLen(h.relPath, sizeof(h.relPath)))));
    if (op == VfsOp::Fstat) {
        outReq.op = static_cast<uint32_t>(MountWireOp::Stat);
    } else if (op == VfsOp::Read) {
        outReq.op     = static_cast<uint32_t>(MountWireOp::Read);
        outReq.offset = req.regs[1];
        outReq.length = req.regs[2];
    } else if (op == VfsOp::Write) {
        outReq.op     = static_cast<uint32_t>(MountWireOp::Write);
        outReq.offset = req.regs[1];
        outReq.length = req.regs[2];
    } else if (op == VfsOp::ReadDir) {
        outReq.op     = static_cast<uint32_t>(MountWireOp::ReadDir);
        outReq.offset = req.regs[1];
    } else if (op == VfsOp::Truncate) {
        outReq.op     = static_cast<uint32_t>(MountWireOp::Truncate);
        outReq.length = req.regs[1];
    } else {
        return false;
    }
    return true;
}

/// @brief Return true when `op` operates on an open VFS handle identifier in `regs[0]`.
/// @param op Incoming `VfsOp` opcode.
/// @return True for handle-scoped operations eligible for external mount delegation.
/// @satisfies VICTORIOS-CORE-004-09
static bool isExtHandleVfsOp(victorios::ipc::VfsOp op) noexcept
{
    using victorios::ipc::VfsOp;
    static constexpr VfsOp kOps[] = { VfsOp::Close, VfsOp::AddRef, VfsOp::GetPath, VfsOp::Fstat, VfsOp::Read,
        VfsOp::Write, VfsOp::ReadDir, VfsOp::Truncate, VfsOp::Fchmod, VfsOp::Fchown, VfsOp::Futimens };
    for (size_t i = 0U; i < (sizeof(kOps) / sizeof(kOps[0])); ++i) {
        if (op == kOps[i])
            return true;
    }
    return false;
}

/// @brief Route handle-based external mount requests when `nodeIdx >= kExtMountHandleBase`.
/// @param op Incoming `VfsOp` opcode.
/// @param req Incoming IPC request message.
/// @param rep Outgoing IPC reply message.
/// @param posixBuf Shared IPC buffer between `posix.elf` and `vfs.elf`.
/// @return True when handled by an external mount.
/// @satisfies VICTORIOS-CORE-004-09
static bool tryDispatchExtHandle(victorios::ipc::VfsOp op, const victorios::ipc::IpcMessage& req,
    victorios::ipc::IpcMessage& rep, victorios::ipc::SharedIpcBuffer* posixBuf) noexcept
{
    if (!isExtHandleVfsOp(op))
        return false;
    const int32_t nodeIdx = static_cast<int32_t>(req.regs[0]);
    if (nodeIdx < victorios::fs::kExtMountHandleBase)
        return false;
    ExtMountOpenHandle* const h = getExtMountHandle(nodeIdx);
    if (h == nullptr) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return true;
    }
    if (tryHandleExtHandleLocal(op, *h, posixBuf, rep))
        return true;
    if (h->disconnected) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNotConn);
        return true;
    }
    const int64_t recRc = extMountState().mounts.checkOwnerRecursion(h->mountId, readCallerPid(posixBuf));
    if (recRc != 0LL) {
        rep.regs[0] = static_cast<uint64_t>(recRc);
        return true;
    }
    victorios::fs::MountWireRep provRep {};
    if (consumeCompletedEnvelope(posixBuf, provRep)) {
        applyHandleMountReply(op, *h, posixBuf, rep, provRep);
        return true;
    }
    victorios::fs::MountWireReq wireReq {};
    if (!buildHandleWireReq(op, *h, req, victorios::sys::readCallerCreds(*posixBuf), wireReq)) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrOpNotSupp);
        return true;
    }
    deferMountRequest(posixBuf, rep, h->mountId, wireReq);
    return true;
}

/// @brief Dispatch external mount registration, unregistration, handle ops, and path ops.
/// @param op Incoming `VfsOp` opcode.
/// @param req Incoming IPC request message.
/// @param rep Outgoing IPC reply message.
/// @param posixBuf Shared IPC buffer between `posix.elf` and `vfs.elf`.
/// @return True when handled by this external mount-provider unit.
/// @satisfies VICTORIOS-CORE-004-09
bool dispatchExternalMountOp(victorios::ipc::VfsOp op, const victorios::ipc::IpcMessage& req,
    victorios::ipc::IpcMessage& rep, victorios::ipc::SharedIpcBuffer* posixBuf) noexcept
{
    if (op == victorios::ipc::VfsOp::MountRegister) {
        handleMountRegister(req, rep, posixBuf);
        return true;
    }
    if (op == victorios::ipc::VfsOp::MountUnregister) {
        handleMountUnregister(req, rep, posixBuf);
        return true;
    }
    if (!extMountState().mounts.hasActiveMounts()
        && (static_cast<int32_t>(req.regs[0]) < victorios::fs::kExtMountHandleBase))
        return false;
    if (tryDispatchExtHandle(op, req, rep, posixBuf))
        return true;
    const victorios::fs::MountWireOp wireOp = mapPathVfsOp(op);
    if (wireOp == victorios::fs::MountWireOp::None)
        return false;
    const victorios::types::StringView fullPath
        = victorios::ipc::readPathFromBuffer(*posixBuf, static_cast<size_t>(req.regs[0]));
    uint32_t mountId = 0U;
    victorios::types::StringView relPath {};
    const int64_t matchRc = extMountState().mounts.resolvePath(fullPath, readCallerPid(posixBuf), mountId, relPath);
    if (matchRc == 1LL)
        return false;
    if (matchRc < 0LL) {
        rep.regs[0] = static_cast<uint64_t>(matchRc);
        return true;
    }
    victorios::fs::MountWireRep provRep {};
    if (consumeCompletedEnvelope(posixBuf, provRep)) {
        const PathMountReplyCtx pctx { op, mountId, fullPath, relPath };
        applyPathMountReply(pctx, posixBuf, req, rep, provRep);
        return true;
    }
    const victorios::sys::ProcessCredentials creds = victorios::sys::readCallerCreds(*posixBuf);
    victorios::fs::MountWireReq wireReq {};
    wireReq.op      = static_cast<uint32_t>(wireOp);
    wireReq.flags   = static_cast<uint32_t>(req.regs[1]);
    wireReq.mode    = static_cast<uint32_t>(req.regs[2]);
    wireReq.uid     = creds.euid;
    wireReq.gid     = creds.egid;
    wireReq.pathLen = static_cast<uint32_t>(copyBoundedStr(wireReq.relPath, sizeof(wireReq.relPath), relPath));
    deferMountRequest(posixBuf, rep, mountId, wireReq);
    return true;
}
